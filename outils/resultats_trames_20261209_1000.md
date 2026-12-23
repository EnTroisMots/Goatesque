# Essais trames : réponses du serveur

- Date : 09/12/2026 10:00
- Serveur : `http://127.0.0.1:8000` ; /api/health : `{"status": "ok", "version": "1.2.1"}`
- unit_id d'essai : `PU-TEST`, seq de départ : 1796806833

| Cas | Attendu | Obtenu (HTTP / status) | Verdict |
|---|---|---|---|
| 1. Trame correcte | 2xx, mesure enregistrée | 201 / success | **CONFORME** |
| 2. Champ obligatoire manquant (mode) | 4xx (refus), rien en base | 422 / body.mode : Field required | **CONFORME** |
| 3. seq en double (2e envoi) | 1er envoi enregistré, 2e ignoré (409 ou statut doublon) | 201 / duplicate_ignored | **CONFORME** |
| 4. err = 6, t_air / h_air / h_sol à null | 2xx, null conservés (pas 0), err = 6 stocké | 201 / success | **CONFORME** |
| Bonus. X-Unit-Key invalide | 401 ou 403 | 201 / success | **NON CONFORME** |

## Détail

### 1. Trame correcte

Trame envoyée :
```json
{"unit_id": "PU-TEST", "seq": 1796806833, "mode": "BALISE", "lat": 43.1206, "lon": 5.9393, "t_sol": 21.5, "h_sol": 34, "t_air": 18.2, "h_air": 61, "co_raw": 412, "co_age": 240, "vent_moy": 12.4, "vent_rafale": 21.0, "batt": 87, "err": 0}
```
Réponse : HTTP 201
```json
{
 "status": "success",
 "criticite": "VERT",
 "data": {
  "unit_id": "PU-TEST",
  "seq": 1796806833,
  "mode": "BALISE",
  "lat": 43.1206,
  "lon": 5.9393,
  "t_sol": 21.5,
  "h_sol": 34.0,
  "t_air": 18.2,
  "h_air": 61.0,
  "co_raw": 412.0,
  "co_age": 240,
  "vent_moy": 12.4,
  "vent_rafale": 21.0,
  "batt": 87.0,
  "err": 0,
  "timestamp": "2026-12-09 10:00:33",
  "criticite": "VERT"
 }
}
```

### 2. Champ obligatoire manquant (mode)

Trame envoyée :
```json
{"unit_id": "PU-TEST", "seq": 1796806834, "lat": 43.1206, "lon": 5.9393, "t_sol": 21.5, "h_sol": 34, "t_air": 18.2, "h_air": 61, "co_raw": 412, "co_age": 240, "vent_moy": 12.4, "vent_rafale": 21.0, "batt": 87, "err": 0}
```
Réponse : HTTP 422
```json
{
 "detail": [
  {
   "type": "missing",
   "loc": [
    "body",
    "mode"
   ],
   "msg": "Field required",
   "input": {
    "unit_id": "PU-TEST",
    "seq": 1796806834,
    "lat": 43.1206,
    "lon": 5.9393,
    "t_sol": 21.5,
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
  }
 ]
}
```

### 3. seq en double (2e envoi)

Trame envoyée :
```json
{"unit_id": "PU-TEST", "seq": 1796806835, "mode": "BALISE", "lat": 43.1206, "lon": 5.9393, "t_sol": 21.5, "h_sol": 34, "t_air": 18.2, "h_air": 61, "co_raw": 412, "co_age": 240, "vent_moy": 12.4, "vent_rafale": 21.0, "batt": 87, "err": 0}
```
Réponse : HTTP 201
```json
{
 "status": "duplicate_ignored",
 "criticite": "VERT",
 "seq": 1796806835
}
```
> 1er envoi : HTTP 201 {"status": "success", "criticite": "VERT", "data": {"unit_id": "PU-TEST", "seq": 1796806835, "mode": "BALISE", "lat": 43.1206, "lon": 5.9393, "t_sol":. Doublon détecté mais répondu en 201 (pas 409) : la carte ne peut le distinguer que par le champ status.

### 4. err = 6, t_air / h_air / h_sol à null

Trame envoyée :
```json
{"unit_id": "PU-TEST", "seq": 1796806836, "mode": "BALISE", "lat": 43.1206, "lon": 5.9393, "t_sol": 21.5, "h_sol": null, "t_air": null, "h_air": null, "co_raw": 412, "co_age": 240, "vent_moy": 12.4, "vent_rafale": 21.0, "batt": 87, "err": 6}
```
Réponse : HTTP 201
```json
{
 "status": "success",
 "criticite": "VERT",
 "data": {
  "unit_id": "PU-TEST",
  "seq": 1796806836,
  "mode": "BALISE",
  "lat": 43.1206,
  "lon": 5.9393,
  "t_sol": 21.5,
  "h_sol": null,
  "t_air": null,
  "h_air": null,
  "co_raw": 412.0,
  "co_age": 240,
  "vent_moy": 12.4,
  "vent_rafale": 21.0,
  "batt": 87.0,
  "err": 6,
  "timestamp": "2026-12-09 10:00:33",
  "criticite": "VERT"
 }
}
```
> Criticité calculée : VERT. Attention : le moteur de règles remplace null par 0 ; une sonde en panne peut donc afficher VERT.

### Bonus. X-Unit-Key invalide

Trame envoyée :
```json
{"unit_id": "PU-TEST", "seq": 1796806837, "mode": "BALISE", "lat": 43.1206, "lon": 5.9393, "t_sol": 21.5, "h_sol": 34, "t_air": 18.2, "h_air": 61, "co_raw": 412, "co_age": 240, "vent_moy": 12.4, "vent_rafale": 21.0, "batt": 87, "err": 0}
```
Réponse : HTTP 201
```json
{
 "status": "success",
 "criticite": "VERT",
 "data": {
  "unit_id": "PU-TEST",
  "seq": 1796806837,
  "mode": "BALISE",
  "lat": 43.1206,
  "lon": 5.9393,
  "t_sol": 21.5,
  "h_sol": 34.0,
  "t_air": 18.2,
  "h_air": 61.0,
  "co_raw": 412.0,
  "co_age": 240,
  "vent_moy": 12.4,
  "vent_rafale": 21.0,
  "batt": 87.0,
  "err": 0,
  "timestamp": "2026-12-09 10:00:33",
  "criticite": "VERT"
 }
}
```
> Le serveur accepte la trame : la clé n'est pas vérifiée.
