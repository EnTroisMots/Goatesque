# 🔥 PyroSentinel — Supervision & Cartographie (PyroMap)

PyroSentinel est un système de surveillance et de détection précoce des départs de feu composé de nœuds terrain (**PyroUnit** en mode `BALISE` ou `SONDE`), d'une API backend (**FastAPI + SQLite**) et d'une interface cartographique temps réel (**PyroMap**).

---

## 📁 Structure du projet

```text
PyroSentinel/
├── main.py                     # API REST & WebSocket (FastAPI) + Base de données SQLite
├── index.html                  # Interface PyroMap Temps Réel (carte, alertes ROUGE, fiches unités)
├── history.html                # Interface Historique & Analytics (filtres temporels, tableau, graphiques)
├── simulate_pyrosentinel.py    # Banc de test API et simulateur temps réel de balises/sondes
├── manifest.json               # Configuration PWA (Progressive Web App)
├── sw.js                       # Service Worker pour le mode PWA
├── icons/                      # Icônes de l'application (icon-192.png, icon-512.png)
└── pyrosentinel.db             # Base de données SQLite (générée automatiquement au démarrage)
```

---

## ⚙️ Prérequis & Installation

Assurez-vous d'avoir **Python 3.9+** installé sur votre machine.

1. **Installer les dépendances Python du backend :**
   ```bash
   pip install fastapi uvicorn pydantic
   ```

2. *(Optionnel)* **Installer `cloudflared`** si vous souhaitez exposer l'interface sur Internet (utile pour tester sur téléphone en 4G/5G ou activer la PWA en HTTPS).

---

## 🚀 Lancement de l'application

Ouvrez **deux terminaux** dans le dossier du projet (un pour le backend, un pour le frontend) :

### 1. Démarrer le serveur Backend (API & WebSocket)
```bash
uvicorn main:app --host 0.0.0.0 --port 8000 --reload
```
* L'API est accessible sur `http://localhost:8000`
* La documentation interactive (Swagger UI) pour tester les requêtes manuellement est disponible sur `http://localhost:8000/docs`

### 2. Démarrer le serveur Frontend (PyroMap)
```bash
python -m http.server 5500 --bind 0.0.0.0
```
* **Supervision Temps Réel :** `http://localhost:5500/index.html`
* **Historique & Analytics :** `http://localhost:5500/history.html`

> **Accès depuis un téléphone sur le même réseau Wi-Fi :** remplacez `localhost` par l'adresse IP locale de votre ordinateur (ex. `http://192.168.1.XX:5500/index.html`).

---

## 🌐 Accès externe & HTTPS (Cloudflare Tunnel)

Pour accéder à l'interface depuis l'extérieur du réseau local ou tester l'installation PWA en HTTPS :

```bash
cloudflared tunnel --url http://localhost:8000
cloudflared tunnel --url http://localhost:5500
```

> **Note importante :** Le port `8000` expose l'API backend et le port `5500` expose l'interface frontend. Pensez à reporter l'URL `*.trycloudflare.com` du port `8000` dans `API_BASE` (`https://...`) et `WS_URL` (`wss://.../ws/alerts`) de `index.html` et `history.html`.

---

## 📡 Contrat de données — Trame actuelle (v1 V2 + ajustements)

Le serveur horodate à la réception (avec recalcul si `retard >= 30 s`), déduplique via `(unit_id, seq)`, mémorise les coordonnées des balises fixes, vérifie `X-Unit-Key` / `X-Fw` et calcule le niveau de criticité (`VERT`, `JAUNE`, `ROUGE`).

### En-têtes HTTP
* `X-Unit-Key` : clé propre à chaque unité (vérifiée si enregistrée en base pour l'unité ; rejet `401` si invalide).
* `X-Fw` : version du firmware de l'unité.

### Envoi d'une mesure (`POST /api/measures`)

#### Exemple en mode `BALISE`
```json
{
  "v": 1,
  "unit_id": "PU-01",
  "seq": 1024,
  "mode": "BALISE",
  "lat": 45.1885,
  "lon": 5.7245,
  "t_sol": 21.5,
  "t_sol_prof": 19.8,
  "h_sol": 34,
  "t_air": 18.2,
  "h_air": 61,
  "co_raw": 412,
  "co_age": 240,
  "vent_moy": 12.4,
  "vent_rafale": 21.0,
  "batt": 87,
  "err": 0
}
```

#### Exemple en mode `SONDE` avec `retard`
```json
{
  "unit_id": "PU-02",
  "seq": 45,
  "mode": "SONDE",
  "lat": 45.1890,
  "lon": 5.7260,
  "t_sol": 24.0,
  "t_sol_prof": null,
  "h_sol": 28,
  "t_air": 22.5,
  "h_air": 50,
  "co_raw": null,
  "co_age": null,
  "vent_moy": 9.8,
  "vent_rafale": 15.2,
  "batt": 81,
  "err": 0,
  "retard": 120
}
```

### Enregistrement au démarrage (`POST /api/units/boot` — optionnel)
```json
{
  "v": 1,
  "unit_id": "PU-01",
  "fw": "1.3.0"
}
```

---

## 🛠️ Dépannage rapide

* **Erreur de colonnes SQLite après une mise à jour du schéma :** arrêtez `uvicorn`, supprimez ou renommez le fichier `pyrosentinel.db`, puis relancez `uvicorn` pour recréer la base proprement.
* **Une unité n'apparaît pas sur la carte en direct (`index.html`) :** vérifiez que sa mesure a bien des coordonnées `lat` / `lon` non nulles et qu'elle date de **moins d'1 heure** (les relevés plus anciens restent visibles dans `history.html`).