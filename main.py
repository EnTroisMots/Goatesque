import re
import sqlite3
import datetime
import os
from typing import List, Optional
from fastapi import FastAPI, WebSocket, WebSocketDisconnect, HTTPException, Header, Request
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel
from fastapi.staticfiles import StaticFiles

# ------------------------------------------------------------------------------
# 1. INITIALISATION DE L'APPLICATION ET DE LA BASE DE DONNÉES
# ------------------------------------------------------------------------------

DB_FILE = "pyrosentinel.db"
app = FastAPI(title="PyroSentinel Backend API", version="1.3.0")

app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)

# Seuil minimum (en secondes) en dessous duquel le champ 'retard' est ignoré
RETARD_MIN_THRESHOLD_S = 30

# Regex optionnelle pour le format PU-XX (ex: PU-01)
UNIT_ID_PATTERN = re.compile(r"^PU-\d{2}$")


def get_db_connection():
    """Crée et retourne une connexion à la base de données SQLite."""
    conn = sqlite3.connect(DB_FILE, timeout=10)
    conn.row_factory = sqlite3.Row
    return conn


def init_db():
    """Initialise les tables 'mesures', 'units' et 'rejected_frames' + migration douce."""
    conn = get_db_connection()
    cursor = conn.cursor()

    cursor.execute("""
        CREATE TABLE IF NOT EXISTS units (
            unit_id TEXT PRIMARY KEY,
            unit_key TEXT,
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
            v INTEGER DEFAULT 1,
            unit_id TEXT NOT NULL,
            seq INTEGER,
            mode TEXT NOT NULL,
            lat REAL,
            lon REAL,
            t_sol REAL,
            t_sol_prof REAL,
            h_sol REAL,
            t_air REAL,
            h_air REAL,
            co_raw REAL,
            co_age INTEGER,
            vent_moy REAL,
            vent_rafale REAL,
            batt REAL,
            err INTEGER DEFAULT 0,
            retard INTEGER,
            timestamp TEXT NOT NULL,
            received_at TEXT,
            criticite TEXT NOT NULL
        )
    """)

    cursor.execute("""
        CREATE TABLE IF NOT EXISTS rejected_frames (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            received_at TEXT NOT NULL,
            unit_id TEXT,
            reason TEXT NOT NULL,
            raw_payload TEXT
        )
    """)

    # Migration douce si une ancienne base SQLite existe déjà
    cursor.execute("PRAGMA table_info(units)")
    unit_cols = {row["name"] for row in cursor.fetchall()}
    if "unit_key" not in unit_cols:
        cursor.execute("ALTER TABLE units ADD COLUMN unit_key TEXT")

    cursor.execute("PRAGMA table_info(mesures)")
    mes_cols = {row["name"] for row in cursor.fetchall()}
    migrations = {
        "v": "INTEGER DEFAULT 1",
        "t_sol_prof": "REAL",
        "retard": "INTEGER",
        "received_at": "TEXT"
    }
    for col, col_def in migrations.items():
        if col not in mes_cols:
            cursor.execute(f"ALTER TABLE mesures ADD COLUMN {col} {col_def}")

    cursor.execute("CREATE INDEX IF NOT EXISTS idx_timestamp ON mesures(timestamp)")
    cursor.execute("CREATE INDEX IF NOT EXISTS idx_unit_id ON mesures(unit_id)")
    cursor.execute("CREATE INDEX IF NOT EXISTS idx_unit_seq ON mesures(unit_id, seq)")
    conn.commit()
    conn.close()


init_db()


def log_rejected_frame(reason: str, raw_payload: str = "", unit_id: Optional[str] = None):
    """Enregistre les trames rejetées (4xx) conformément à la section 6 de la spec."""
    try:
        conn = get_db_connection()
        cursor = conn.cursor()
        now_str = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
        cursor.execute("""
            INSERT INTO rejected_frames (received_at, unit_id, reason, raw_payload)
            VALUES (?, ?, ?, ?)
        """, (now_str, unit_id, reason, raw_payload[:2000]))
        conn.commit()
        conn.close()
    except Exception:
        pass


@app.exception_handler(RequestValidationError)
async def validation_exception_handler(request: Request, exc: RequestValidationError):
    """Intercepte les erreurs 422 Pydantic pour les journaliser dans rejected_frames."""
    raw_body = ""
    unit_id = None
    try:
        body_bytes = await request.body()
        raw_body = body_bytes.decode("utf-8", errors="replace")
        import json
        parsed = json.loads(raw_body)
        if isinstance(parsed, dict):
            unit_id = parsed.get("unit_id")
    except Exception:
        pass

    reason = "; ".join([f"{'.'.join(str(x) for x in e['loc'])}: {e['msg']}" for e in exc.errors()])
    if request.url.path == "/api/measures":
        log_rejected_frame(reason=f"422 Validation: {reason}", raw_payload=raw_body, unit_id=unit_id)

    return JSONResponse(
        status_code=422,
        content={"status": "rejected", "reason": reason, "detail": exc.errors()}
    )


# ------------------------------------------------------------------------------
# 2. MODÈLES DE DONNÉES (Pydantic - Trame v1 V2 + anticipation remarques V3)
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


class UnitAssociateInput(BaseModel):
    unit_id: str
    lat: float
    lon: float
    accuracy: Optional[float] = None
    timestamp: Optional[str] = None


class MeasureInput(BaseModel):
    # v devient optionnel (défaut = 1) pour éviter de le répéter à chaque trame si fixé au boot/en-tête
    v: Optional[int] = 1
    unit_id: str
    seq: int
    mode: str  # "BALISE" ou "SONDE"
    lat: Optional[float] = None
    lon: Optional[float] = None
    # Température sol surface (DS18B20) + température sol profonde (Thermocouple K)
    t_sol: Optional[float] = None
    t_sol_prof: Optional[float] = None
    h_sol: Optional[float] = None
    t_air: Optional[float] = None
    h_air: Optional[float] = None
    co_raw: Optional[float] = None
    co_age: Optional[int] = None
    vent_moy: Optional[float] = None
    vent_rafale: Optional[float] = None
    batt: Optional[float] = None
    err: int = 0
    # Facultatif : ancienneté en secondes (pris en compte à partir de RETARD_MIN_THRESHOLD_S)
    retard: Optional[int] = None


# ------------------------------------------------------------------------------
# 3. MOTEUR DE RÈGLES MÉTIER
# ------------------------------------------------------------------------------

def evaluer_criticite(
    co_raw: Optional[float],
    t_air: Optional[float],
    t_sol: Optional[float],
    t_sol_prof: Optional[float] = None
) -> str:
    """
    Évalue le niveau de criticité (VERT, JAUNE, ROUGE) côté serveur.
    Prend en compte les deux sondes de sol (DS18B20 surface et Thermocouple K profond).
    """
    co_val = co_raw if co_raw is not None else 0.0
    air_val = t_air if t_air is not None else 0.0
    sol_val = t_sol if t_sol is not None else 0.0
    sol_prof_val = t_sol_prof if t_sol_prof is not None else 0.0

    # Seuils ROUGE (ex: Thermocouple K profond montant plus haut lors d'un feu couvant)
    if co_val >= 1500 or air_val >= 55.0 or sol_val >= 70.0 or sol_prof_val >= 120.0:
        return "ROUGE"

    # Seuils JAUNE
    if co_val >= 800 or air_val >= 40.0 or sol_val >= 50.0 or sol_prof_val >= 75.0:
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
    return {"status": "ok", "version": "1.3.0", "retard_threshold_s": RETARD_MIN_THRESHOLD_S}


@app.post("/api/units/boot", status_code=200)
def register_unit_boot(
    boot: UnitBootInput,
    x_unit_key: Optional[str] = Header(default=None, alias="X-Unit-Key"),
    x_fw: Optional[str] = Header(default=None, alias="X-Fw")
):
    """Enregistre la version firmware, la clé et la version de trame au démarrage."""
    now_str = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    fw_val = x_fw or boot.fw
    conn = get_db_connection()
    cursor = conn.cursor()

    cursor.execute("SELECT lat, lon, unit_key FROM units WHERE unit_id = ?", (boot.unit_id,))
    existing = cursor.fetchone()

    lat = boot.lat if boot.lat is not None else (existing["lat"] if existing else None)
    lon = boot.lon if boot.lon is not None else (existing["lon"] if existing else None)
    key_val = x_unit_key if x_unit_key is not None else (existing["unit_key"] if existing else None)

    cursor.execute("""
        INSERT INTO units (unit_id, unit_key, fw, protocol_v, lat, lon, last_boot)
        VALUES (?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(unit_id) DO UPDATE SET
            unit_key = COALESCE(excluded.unit_key, units.unit_key),
            fw = excluded.fw,
            protocol_v = excluded.protocol_v,
            lat = COALESCE(excluded.lat, units.lat),
            lon = COALESCE(excluded.lon, units.lon),
            last_boot = excluded.last_boot
    """, (boot.unit_id, key_val, fw_val, boot.v, lat, lon, now_str))

    conn.commit()
    conn.close()
    return {"status": "registered", "unit_id": boot.unit_id, "fw": fw_val, "v": boot.v}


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


@app.post("/api/units/associate", status_code=200)
def associate_unit_from_qr(payload: UnitAssociateInput):
    """Endpoint utilisé par le scan QR mobile pour associer le GPS d'une balise."""
    conn = get_db_connection()
    cursor = conn.cursor()
    cursor.execute("""
        INSERT INTO units (unit_id, lat, lon)
        VALUES (?, ?, ?)
        ON CONFLICT(unit_id) DO UPDATE SET
            lat = excluded.lat,
            lon = excluded.lon
    """, (payload.unit_id, payload.lat, payload.lon))
    conn.commit()
    conn.close()
    return {"status": "associated", "unit_id": payload.unit_id, "lat": payload.lat, "lon": payload.lon}


@app.post("/api/measures", status_code=201)
async def ingest_measure(
    measure: MeasureInput,
    x_unit_key: Optional[str] = Header(default=None, alias="X-Unit-Key"),
    x_fw: Optional[str] = Header(default=None, alias="X-Fw")
):
    """
    Ingère la trame v1 (V2 + remarques V3) :
    - Vérifie les en-têtes X-Unit-Key / X-Fw
    - Gère le seuil minimum sur 'retard' (heure_mesure = heure_reception - retard si >= seuil)
    - Supporte t_sol (DS18B20) et t_sol_prof (Thermocouple K)
    - Évite les doublons sur (unit_id, seq)
    - Complète la position GPS des balises si null
    - Calcule la criticité (VERT / JAUNE / ROUGE) et la renvoie en 201
    """
    mode_norm = measure.mode.strip().upper()
    if mode_norm not in ("BALISE", "SONDE"):
        reason = f"mode invalide '{measure.mode}' (attendu: BALISE ou SONDE)"
        log_rejected_frame(reason=reason, raw_payload=measure.model_dump_json(), unit_id=measure.unit_id)
        raise HTTPException(status_code=422, detail=reason)

    if measure.seq < 0 or measure.seq > 4294967295:
        reason = f"seq hors bornes ({measure.seq})"
        log_rejected_frame(reason=reason, raw_payload=measure.model_dump_json(), unit_id=measure.unit_id)
        raise HTTPException(status_code=422, detail=reason)

    if measure.retard is not None and measure.retard < 0:
        reason = f"retard négatif invalide ({measure.retard})"
        log_rejected_frame(reason=reason, raw_payload=measure.model_dump_json(), unit_id=measure.unit_id)
        raise HTTPException(status_code=422, detail=reason)

    conn = get_db_connection()
    cursor = conn.cursor()

    # Vérification de X-Unit-Key si une clé est enregistrée en base pour cette unité
    cursor.execute("SELECT lat, lon, unit_key, fw, protocol_v FROM units WHERE unit_id = ?", (measure.unit_id,))
    unit_row = cursor.fetchone()

    if unit_row and unit_row["unit_key"]:
        if not x_unit_key or x_unit_key != unit_row["unit_key"]:
            conn.close()
            reason = "X-Unit-Key manquant ou invalide"
            log_rejected_frame(reason=reason, raw_payload=measure.model_dump_json(), unit_id=measure.unit_id)
            raise HTTPException(status_code=401, detail=reason)

    # Anti-doublon sur (unit_id, seq)
    cursor.execute(
        "SELECT id, criticite FROM mesures WHERE unit_id = ? AND seq = ? LIMIT 1",
        (measure.unit_id, measure.seq)
    )
    dup = cursor.fetchone()
    if dup:
        conn.close()
        return {"status": "duplicate_ignored", "criticite": dup["criticite"], "seq": measure.seq}

    lat = measure.lat
    lon = measure.lon

    # Si BALISE et lat/lon null, récupérer la position enregistrée de la balise
    if (lat is None or lon is None) and mode_norm == "BALISE":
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

    # Mise à jour des métadonnées fixes de l'unité (fw via X-Fw, v, lat/lon en BALISE)
    effective_v = measure.v if measure.v is not None else (unit_row["protocol_v"] if unit_row and unit_row["protocol_v"] else 1)
    cursor.execute("""
        INSERT INTO units (unit_id, unit_key, fw, protocol_v, lat, lon)
        VALUES (?, ?, ?, ?, ?, ?)
        ON CONFLICT(unit_id) DO UPDATE SET
            unit_key = COALESCE(excluded.unit_key, units.unit_key),
            fw = COALESCE(excluded.fw, units.fw),
            protocol_v = COALESCE(excluded.protocol_v, units.protocol_v),
            lat = CASE WHEN ? = 'BALISE' AND excluded.lat IS NOT NULL THEN excluded.lat ELSE units.lat END,
            lon = CASE WHEN ? = 'BALISE' AND excluded.lon IS NOT NULL THEN excluded.lon ELSE units.lon END
    """, (
        measure.unit_id, x_unit_key, x_fw, effective_v,
        lat if mode_norm == "BALISE" else None,
        lon if mode_norm == "BALISE" else None,
        mode_norm, mode_norm
    ))

    # Calcul de l'horodatage : heure_mesure = heure_reception - retard (si retard >= seuil)
    now_dt = datetime.datetime.now()
    received_at_str = now_dt.strftime("%Y-%m-%d %H:%M:%S")

    effective_retard = None
    if measure.retard is not None and measure.retard >= RETARD_MIN_THRESHOLD_S:
        effective_retard = measure.retard
        measure_dt = now_dt - datetime.timedelta(seconds=effective_retard)
    else:
        measure_dt = now_dt

    measure_time_str = measure_dt.strftime("%Y-%m-%d %H:%M:%S")

    criticite = evaluer_criticite(
        co_raw=measure.co_raw,
        t_air=measure.t_air,
        t_sol=measure.t_sol,
        t_sol_prof=measure.t_sol_prof
    )

    cursor.execute("""
        INSERT INTO mesures (
            v, unit_id, seq, mode, lat, lon,
            t_sol, t_sol_prof, h_sol, t_air, h_air,
            co_raw, co_age, vent_moy, vent_rafale,
            batt, err, retard, timestamp, received_at, criticite
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    """, (
        effective_v, measure.unit_id, measure.seq, mode_norm, lat, lon,
        measure.t_sol, measure.t_sol_prof, measure.h_sol, measure.t_air, measure.h_air,
        measure.co_raw, measure.co_age, measure.vent_moy, measure.vent_rafale,
        measure.batt, measure.err, effective_retard, measure_time_str, received_at_str, criticite
    ))
    conn.commit()
    conn.close()

    record = {
        "v": effective_v,
        "unit_id": measure.unit_id,
        "seq": measure.seq,
        "mode": mode_norm,
        "lat": lat,
        "lon": lon,
        "t_sol": measure.t_sol,
        "t_sol_prof": measure.t_sol_prof,
        "h_sol": measure.h_sol,
        "t_air": measure.t_air,
        "h_air": measure.h_air,
        "co_raw": measure.co_raw,
        "co_age": measure.co_age,
        "vent_moy": measure.vent_moy,
        "vent_rafale": measure.vent_rafale,
        "batt": measure.batt,
        "err": measure.err,
        "retard": effective_retard,
        "timestamp": measure_time_str,
        "received_at": received_at_str,
        "criticite": criticite
    }

    await manager.broadcast({
        "type": "MEASURE_UPDATE",
        "data": record
    })

    return {"status": "success", "criticite": criticite, "data": record}


@app.get("/api/measures/rejected")
def get_rejected_frames(limit: int = 50):
    """Permet de consulter les dernières trames rejetées (4xx)."""
    conn = get_db_connection()
    cursor = conn.cursor()
    cursor.execute("SELECT * FROM rejected_frames ORDER BY id DESC LIMIT ?", (limit,))
    rows = [dict(row) for row in cursor.fetchall()]
    conn.close()
    return rows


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

if os.path.isdir("icons"):
    app.mount("/icons", StaticFiles(directory="icons"), name="icons")

# Sert index.html, history.html, config.js, manifest.json, sw.js à la racine
app.mount("/", StaticFiles(directory=".", html=True), name="frontend")