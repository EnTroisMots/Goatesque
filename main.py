import sqlite3
import datetime
from typing import List, Optional
from fastapi import FastAPI, WebSocket, WebSocketDisconnect, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel

# ------------------------------------------------------------------------------
# 1. INITIALISATION DE L'APPLICATION ET DE LA BASE DE DONNÉES
# ------------------------------------------------------------------------------

DB_FILE = "pyrosentinel.db"
app = FastAPI(title="PyroSentinel Backend API", version="1.2.1")

app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)


def get_db_connection():
    """Crée et retourne une connexion à la base de données SQLite."""
    conn = sqlite3.connect(DB_FILE, timeout=10)
    conn.row_factory = sqlite3.Row
    return conn


def init_db():
    """Initialise les tables 'mesures' et 'units' et leurs index."""
    conn = get_db_connection()
    cursor = conn.cursor()

    cursor.execute("""
        CREATE TABLE IF NOT EXISTS units (
            unit_id TEXT PRIMARY KEY,
            fw TEXT,
            protocol_v INTEGER DEFAULT 1,
            lat REAL,
            lon REAL,
            last_boot TEXT
        )
    """)

    cursor.execute("""
        CREATE TABLE IF NOT EXISTS mesures (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            unit_id TEXT NOT NULL,
            seq INTEGER,
            mode TEXT NOT NULL,
            lat REAL,
            lon REAL,
            t_sol REAL,
            h_sol REAL,
            t_air REAL,
            h_air REAL,
            co_raw REAL,
            co_age INTEGER,
            vent_moy REAL,
            vent_rafale REAL,
            batt REAL,
            err INTEGER DEFAULT 0,
            timestamp TEXT NOT NULL,
            criticite TEXT NOT NULL
        )
    """)

    cursor.execute("CREATE INDEX IF NOT EXISTS idx_timestamp ON mesures(timestamp)")
    cursor.execute("CREATE INDEX IF NOT EXISTS idx_unit_id ON mesures(unit_id)")
    cursor.execute("CREATE INDEX IF NOT EXISTS idx_unit_seq ON mesures(unit_id, seq)")
    conn.commit()
    conn.close()


init_db()


# ------------------------------------------------------------------------------
# 2. MODÈLES DE DONNÉES (Pydantic - Trame v1)
# ------------------------------------------------------------------------------

class UnitBootInput(BaseModel):
    v: int = 1
    unit_id: str
    fw: str
    lat: Optional[float] = None
    lon: Optional[float] = None


class UnitLocationInput(BaseModel):
    lat: float
    lon: float


class MeasureInput(BaseModel):
    unit_id: str
    seq: Optional[int] = None
    mode: str  # "BALISE" ou "SONDE"
    lat: Optional[float] = None
    lon: Optional[float] = None
    t_sol: Optional[float] = None
    h_sol: Optional[float] = None
    t_air: Optional[float] = None
    h_air: Optional[float] = None
    co_raw: Optional[float] = None
    co_age: Optional[int] = None
    vent_moy: Optional[float] = None
    vent_rafale: Optional[float] = None
    batt: Optional[float] = None
    err: int = 0


# ------------------------------------------------------------------------------
# 3. MOTEUR DE RÈGLES MÉTIER
# ------------------------------------------------------------------------------

def evaluer_criticite(
    co_raw: Optional[float],
    t_air: Optional[float],
    t_sol: Optional[float]
) -> str:
    """
    Évalue le niveau de criticité (VERT, JAUNE, ROUGE) côté serveur.
    Seuils ajustables ici sans reflasher les balises.
    """
    co_val = co_raw if co_raw is not None else 0.0
    air_val = t_air if t_air is not None else 0.0
    sol_val = t_sol if t_sol is not None else 0.0

    if co_val >= 1500 or air_val >= 55.0 or sol_val >= 70.0:
        return "ROUGE"

    if co_val >= 800 or air_val >= 40.0 or sol_val >= 50.0:
        return "JAUNE"

    return "VERT"


# ------------------------------------------------------------------------------
# 4. GESTIONNAIRE DE WEBSOCKETS
# ------------------------------------------------------------------------------

class ConnectionManager:
    def __init__(self):
        self.active_connections: List[WebSocket] = []

    async def connect(self, websocket: WebSocket):
        await websocket.accept()
        self.active_connections.append(websocket)

    def disconnect(self, websocket: WebSocket):
        if websocket in self.active_connections:
            self.active_connections.remove(websocket)

    async def broadcast(self, message: dict):
        """Diffuse un message JSON à tous les clients connectés."""
        for connection in list(self.active_connections):
            try:
                await connection.send_json(message)
            except Exception:
                self.disconnect(connection)


manager = ConnectionManager()


# ------------------------------------------------------------------------------
# 5. ENDPOINTS DE L'API REST & WEBSOCKET
# ------------------------------------------------------------------------------

@app.get("/api/health")
def health_check():
    return {"status": "ok", "version": "1.2.1"}


@app.post("/api/units/boot", status_code=200)
def register_unit_boot(boot: UnitBootInput):
    """Enregistre la version firmware et la version de trame au démarrage d'une unité."""
    now_str = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    conn = get_db_connection()
    cursor = conn.cursor()

    cursor.execute("SELECT lat, lon FROM units WHERE unit_id = ?", (boot.unit_id,))
    existing = cursor.fetchone()

    lat = boot.lat if boot.lat is not None else (existing["lat"] if existing else None)
    lon = boot.lon if boot.lon is not None else (existing["lon"] if existing else None)

    cursor.execute("""
        INSERT INTO units (unit_id, fw, protocol_v, lat, lon, last_boot)
        VALUES (?, ?, ?, ?, ?, ?)
        ON CONFLICT(unit_id) DO UPDATE SET
            fw = excluded.fw,
            protocol_v = excluded.protocol_v,
            lat = COALESCE(excluded.lat, units.lat),
            lon = COALESCE(excluded.lon, units.lon),
            last_boot = excluded.last_boot
    """, (boot.unit_id, boot.fw, boot.v, lat, lon, now_str))

    conn.commit()
    conn.close()
    return {"status": "registered", "unit_id": boot.unit_id, "fw": boot.fw, "v": boot.v}


@app.post("/api/units/{unit_id}/location", status_code=200)
def set_unit_location(unit_id: str, loc: UnitLocationInput):
    """Enregistre la position fixe d'une balise lors de sa pose sur le terrain."""
    conn = get_db_connection()
    cursor = conn.cursor()
    cursor.execute("""
        INSERT INTO units (unit_id, lat, lon)
        VALUES (?, ?, ?)
        ON CONFLICT(unit_id) DO UPDATE SET
            lat = excluded.lat,
            lon = excluded.lon
    """, (unit_id, loc.lat, loc.lon))
    conn.commit()
    conn.close()
    return {"status": "updated", "unit_id": unit_id, "lat": loc.lat, "lon": loc.lon}


@app.post("/api/measures", status_code=201)
async def ingest_measure(measure: MeasureInput):
    """
    Ingère la trame v1 allégée, date à la réception, évite les doublons (seq),
    complète la position GPS des balises si null, calcule la criticité et diffuse via WebSocket.
    """
    mode_norm = measure.mode.strip().upper()
    if mode_norm not in ("BALISE", "SONDE"):
        raise HTTPException(status_code=422, detail="mode invalide (attendu: BALISE ou SONDE)")

    lat = measure.lat
    lon = measure.lon

    conn = get_db_connection()
    cursor = conn.cursor()

    # Anti-doublon sur (unit_id, seq)
    if measure.seq is not None:
        cursor.execute(
            "SELECT id, criticite FROM mesures WHERE unit_id = ? AND seq = ? LIMIT 1",
            (measure.unit_id, measure.seq)
        )
        dup = cursor.fetchone()
        if dup:
            conn.close()
            return {"status": "duplicate_ignored", "criticite": dup["criticite"], "seq": measure.seq}

    # Si BALISE et lat/lon null, récupérer la position enregistrée de la balise
    if (lat is None or lon is None) and mode_norm == "BALISE":
        cursor.execute("SELECT lat, lon FROM units WHERE unit_id = ?", (measure.unit_id,))
        unit_row = cursor.fetchone()
        if unit_row and unit_row["lat"] is not None and unit_row["lon"] is not None:
            lat = unit_row["lat"]
            lon = unit_row["lon"]
        else:
            cursor.execute("""
                SELECT lat, lon FROM mesures
                WHERE unit_id = ? AND lat IS NOT NULL AND lon IS NOT NULL
                ORDER BY id DESC LIMIT 1
            """, (measure.unit_id,))
            last_pos = cursor.fetchone()
            if last_pos:
                lat = last_pos["lat"]
                lon = last_pos["lon"]

    # Si lat/lon fournis pour une BALISE, mémoriser sa position de pose
    if lat is not None and lon is not None and mode_norm == "BALISE":
        cursor.execute("""
            INSERT INTO units (unit_id, lat, lon)
            VALUES (?, ?, ?)
            ON CONFLICT(unit_id) DO UPDATE SET
                lat = excluded.lat,
                lon = excluded.lon
        """, (measure.unit_id, lat, lon))

    current_time = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    criticite = evaluer_criticite(
        co_raw=measure.co_raw,
        t_air=measure.t_air,
        t_sol=measure.t_sol
    )

    cursor.execute("""
        INSERT INTO mesures (
            unit_id, seq, mode, lat, lon,
            t_sol, h_sol, t_air, h_air,
            co_raw, co_age, vent_moy, vent_rafale,
            batt, err, timestamp, criticite
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    """, (
        measure.unit_id, measure.seq, mode_norm, lat, lon,
        measure.t_sol, measure.h_sol, measure.t_air, measure.h_air,
        measure.co_raw, measure.co_age, measure.vent_moy, measure.vent_rafale,
        measure.batt, measure.err, current_time, criticite
    ))
    conn.commit()
    conn.close()

    record = {
        "unit_id": measure.unit_id,
        "seq": measure.seq,
        "mode": mode_norm,
        "lat": lat,
        "lon": lon,
        "t_sol": measure.t_sol,
        "h_sol": measure.h_sol,
        "t_air": measure.t_air,
        "h_air": measure.h_air,
        "co_raw": measure.co_raw,
        "co_age": measure.co_age,
        "vent_moy": measure.vent_moy,
        "vent_rafale": measure.vent_rafale,
        "batt": measure.batt,
        "err": measure.err,
        "timestamp": current_time,
        "criticite": criticite
    }

    await manager.broadcast({
        "type": "MEASURE_UPDATE",
        "data": record
    })

    return {"status": "success", "criticite": criticite, "data": record}


@app.get("/api/measures/latest")
def get_latest_measures():
    """Récupère la dernière mesure connue pour chaque unité active."""
    conn = get_db_connection()
    cursor = conn.cursor()
    cursor.execute("""
        SELECT m.* FROM mesures m
        INNER JOIN (
            SELECT unit_id, MAX(id) as max_id
            FROM mesures
            GROUP BY unit_id
        ) latest ON m.id = latest.max_id
    """)
    rows = [dict(row) for row in cursor.fetchall()]
    conn.close()
    return rows


@app.get("/api/units/{unit_id}/history")
def get_unit_history(unit_id: str, limit: int = 50):
    """Récupère l'historique récent d'une unité spécifique."""
    conn = get_db_connection()
    cursor = conn.cursor()
    cursor.execute("""
        SELECT * FROM mesures
        WHERE unit_id = ?
        ORDER BY id DESC
        LIMIT ?
    """, (unit_id, limit))
    rows = [dict(row) for row in cursor.fetchall()]
    conn.close()

    if not rows:
        raise HTTPException(status_code=404, detail="Unité non trouvée ou aucune donnée disponible")

    return rows


@app.websocket("/ws/alerts")
async def websocket_endpoint(websocket: WebSocket):
    """Canal WebSocket pour l'interface PyroMap."""
    await manager.connect(websocket)
    try:
        while True:
            await websocket.receive_text()
    except WebSocketDisconnect:
        manager.disconnect(websocket)


@app.get("/api/measures/history")
def get_measures_history(
    unit_id: Optional[str] = None,
    start_date: Optional[str] = None,
    end_date: Optional[str] = None,
    limit: int = 300
):
    conn = get_db_connection()
    cursor = conn.cursor()

    query = "SELECT * FROM mesures WHERE 1=1"
    params = []

    if start_date:
        query += " AND REPLACE(timestamp, 'T', ' ') >= ?"
        params.append(start_date)

    if unit_id:
        query += " AND unit_id = ?"
        params.append(unit_id)

    if end_date:
        query += " AND REPLACE(timestamp, 'T', ' ') <= ?"
        params.append(end_date)

    query += " ORDER BY id DESC LIMIT ?"
    params.append(limit)

    cursor.execute(query, params)
    rows = [dict(row) for row in cursor.fetchall()]
    conn.close()
    return rows