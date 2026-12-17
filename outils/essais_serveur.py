#!/usr/bin/env python3
"""
essais_serveur.py - PyroSentinel : batterie de tests du serveur (API v1.3.0)

Envoie une série de requêtes au serveur de Dimitri, compare chaque réponse
à ce que la trame v1 (V2) prévoit, et écrit une fiche Markdown.

Chaque lancement utilise un unit_id unique (PU-T<heure>) : on peut relancer
sans créer de faux doublons ni de conflits de clé.

    pip install requests
    python essais_serveur.py                       (serveur local)
    python essais_serveur.py --url http://xxx:8000
"""
import argparse
import datetime as dt
import json
import time

import requests

S = requests.Session()
RESULTATS = []          # (famille, nom, attendu, obtenu, verdict, remarque)


def base_trame(unit, seq, **kw):
    t = {"v": 1, "unit_id": unit, "seq": seq, "mode": "BALISE",
         "lat": 43.1206, "lon": 5.9393,
         "t_sol": 21.5, "t_sol_prof": 22.0, "h_sol": 34, "t_air": 18.2, "h_air": 61,
         "co_raw": 412, "co_age": 240, "vent_moy": 12.4, "vent_rafale": 21.0,
         "batt": 87, "err": 0}
    t.update(kw)
    return t


def post(url, corps, cle=None, fw=None):
    h = {"Content-Type": "application/json"}
    if cle is not None:
        h["X-Unit-Key"] = cle
    if fw is not None:
        h["X-Fw"] = fw
    try:
        r = S.post(url, data=json.dumps(corps), headers=h, timeout=10)
    except requests.RequestException as e:
        return None, {"erreur_reseau": str(e)}
    try:
        return r.status_code, r.json()
    except ValueError:
        return r.status_code, {"brut": r.text[:300]}


def noter(famille, nom, attendu, code, corps, ok, remarque=""):
    st = corps.get("status", corps.get("detail", "")) if isinstance(corps, dict) else ""
    obtenu = f"{code} {st}".strip()
    if isinstance(corps, dict) and "criticite" in corps:
        obtenu += f" / {corps['criticite']}"
    RESULTATS.append((famille, nom, attendu, obtenu[:90], "OK" if ok else "ÉCART", remarque))
    print(f"{'OK   ' if ok else 'ÉCART'}  {famille:12} {nom}  ->  {obtenu[:70]}")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--url", default="http://127.0.0.1:8000")
    a = p.parse_args()
    B = a.url.rstrip("/")
    M = B + "/api/measures"
    t0 = int(time.time())
    U = f"PU-T{t0 % 100000}"        # unité de test, unique par lancement
    seq = [t0]

    def s():
        seq[0] += 1
        return seq[0]

    # ---------------------------------------------------------------- santé
    try:
        h = S.get(B + "/api/health", timeout=10).json()
    except Exception as e:  # noqa: BLE001
        print("Serveur injoignable :", e)
        return
    noter("Santé", "GET /api/health", "status ok", 200, h, h.get("status") == "ok",
          f"version {h.get('version')}")

    # ---------------------------------------------------------- 1. format
    c, b = post(M, base_trame(U, s()))
    noter("Format", "trame complète correcte", "201 success", c, b, c == 201 and b.get("status") == "success")

    for champ in ("unit_id", "seq", "mode"):
        t = base_trame(U, s())
        del t[champ]
        c, b = post(M, t)
        noter("Format", f"champ obligatoire absent : {champ}", "422", c, b, c == 422)

    c, b = post(M, base_trame(U, s(), mode="ROBOT"))
    noter("Format", "mode invalide (ROBOT)", "422", c, b, c == 422)
    c, b = post(M, base_trame(U, s(), mode="sonde"))
    noter("Format", "mode en minuscules (sonde)", "201, normalisé SONDE", c, b,
          c == 201 and b.get("data", {}).get("mode") == "SONDE")
    c, b = post(M, base_trame(U, -1))
    noter("Format", "seq négatif", "422", c, b, c == 422)
    c, b = post(M, base_trame(U, 4294967296))
    noter("Format", "seq > 2^32-1", "422", c, b, c == 422)
    c, b = post(M, base_trame(U, s(), t_air="chaud"))
    noter("Format", "type faux (t_air = texte)", "422", c, b, c == 422)
    try:
        r = S.post(M, data="{pas du json", headers={"Content-Type": "application/json"}, timeout=10)
        c, b = r.status_code, (r.json() if r.headers.get("content-type", "").startswith("application/json") else {})
    except requests.RequestException as e:
        c, b = None, {"erreur_reseau": str(e)}
    noter("Format", "JSON cassé", "422", c, b, c == 422)
    c, b = post(M, base_trame(U, s(), champ_inconnu=123))
    noter("Format", "champ inconnu en plus", "201 (ignoré)", c, b, c == 201,
          "toléré : utile si la trame évolue")

    # --------------------------------------------------------- 2. null / err
    t = base_trame(U, s(), err=6, t_air=None, h_air=None, h_sol=None)
    c, b = post(M, t)
    d = b.get("data", {}) if isinstance(b, dict) else {}
    ok = c == 201 and d.get("t_air") is None and d.get("h_sol") is None and d.get("err") == 6
    noter("Null / err", "err = 6, champs à null", "201, null conservés", c, b, ok)
    t = base_trame(U, s(), err=29, t_sol=None, t_sol_prof=None, h_sol=None, co_raw=None,
                   vent_moy=None, vent_rafale=None, t_air=34.6, h_air=38)
    c, b = post(M, t)
    noter("Null / err", "trame réelle de la carte (err = 29)", "201", c, b, c == 201)
    t = base_trame(U, s(), err=1, t_sol=None, t_sol_prof=None)
    c, b = post(M, t)
    noter("Null / err", "sondes de sol en panne (t_sol = null)", "pas VERT (état inconnu)", c, b,
          c == 201 and b.get("criticite") != "VERT",
          "si VERT : un capteur en panne est affiché « pas de danger »")

    # ------------------------------------------------------------ 3. doublon
    sq = s()
    post(M, base_trame(U, sq))
    c, b = post(M, base_trame(U, sq, t_air=50.0))
    noter("Doublon", "même (unit_id, seq) renvoyé", "ignoré", c, b, b.get("status") == "duplicate_ignored",
          "répondu en 201 : la carte ne le voit qu'au champ status")
    c, b = post(M, base_trame(U + "B", sq))
    noter("Doublon", "même seq, autre unité", "201 success", c, b, c == 201 and b.get("status") == "success")

    # ------------------------------------------------------------- 4. seuils
    cas = [("t_air", 39.9, "VERT"), ("t_air", 40.0, "JAUNE"), ("t_air", 55.0, "ROUGE"),
           ("t_sol", 49.9, "VERT"), ("t_sol", 50.0, "JAUNE"), ("t_sol", 70.0, "ROUGE"),
           ("t_sol_prof", 74.9, "VERT"), ("t_sol_prof", 75.0, "JAUNE"), ("t_sol_prof", 120.0, "ROUGE"),
           ("co_raw", 799, "VERT"), ("co_raw", 800, "JAUNE"), ("co_raw", 1500, "ROUGE")]
    for champ, val, attendu in cas:
        c, b = post(M, base_trame(U, s(), **{champ: val}))
        noter("Seuils", f"{champ} = {val}", attendu, c, b, b.get("criticite") == attendu)

    # ------------------------------------------------------- 5. clé d'unité
    UK = U + "K"
    c, b = post(M, base_trame(UK, s()))
    noter("Clé", "unité sans clé enregistrée, sans en-tête", "201", c, b, c == 201)
    c, b = post(B + "/api/units/boot", {"v": 1, "unit_id": UK, "fw": "riadil-test", "lat": 43.12, "lon": 5.94},
                cle="CLE-SECRETE", fw="riadil-test")
    noter("Clé", "POST /api/units/boot avec X-Unit-Key", "200 registered", c, b,
          c == 200 and b.get("status") == "registered")
    c, b = post(M, base_trame(UK, s()))
    noter("Clé", "après boot : trame sans clé", "401", c, b, c == 401)
    c, b = post(M, base_trame(UK, s()), cle="MAUVAISE")
    noter("Clé", "après boot : mauvaise clé", "401", c, b, c == 401)
    c, b = post(M, base_trame(UK, s()), cle="CLE-SECRETE")
    noter("Clé", "après boot : bonne clé", "201", c, b, c == 201)

    # --------------------------------------------- 6. position et retard
    c, b = post(M, base_trame(UK, s(), lat=None, lon=None), cle="CLE-SECRETE")
    d = b.get("data", {}) if isinstance(b, dict) else {}
    noter("Position", "BALISE sans lat/lon", "position reprise de l'unité", c, b,
          c == 201 and d.get("lat") is not None, f"lat={d.get('lat')} lon={d.get('lon')}")
    US = U + "S"
    c, b = post(M, base_trame(US, s(), mode="SONDE", lat=None, lon=None))
    d = b.get("data", {}) if isinstance(b, dict) else {}
    noter("Position", "SONDE sans lat/lon (unité inconnue)", "201, position null", c, b,
          c == 201 and d.get("lat") is None)
    c, b = post(B + f"/api/units/{US}/location", {"lat": 43.13, "lon": 5.95})
    noter("Position", "POST /api/units/{id}/location", "200 updated", c, b, c == 200)
    c, b = post(B + "/api/units/associate", {"unit_id": US, "lat": 43.14, "lon": 5.96, "accuracy": 8.0})
    noter("Position", "POST /api/units/associate (QR mobile)", "200 associated", c, b, c == 200)

    c, b = post(M, base_trame(U, s(), retard=10))
    d = b.get("data", {}) if isinstance(b, dict) else {}
    noter("Retard", "retard = 10 s (< seuil 30)", "201, retard ignoré", c, b,
          c == 201 and d.get("retard") is None)
    c, b = post(M, base_trame(U, s(), retard=120))
    d = b.get("data", {}) if isinstance(b, dict) else {}
    ok = False
    try:
        ok = c == 201 and (dt.datetime.fromisoformat(d["received_at"]) -
                           dt.datetime.fromisoformat(d["timestamp"])).total_seconds() == 120
    except Exception:  # noqa: BLE001
        pass
    noter("Retard", "retard = 120 s", "201, heure de mesure = réception - 120 s", c, b, ok)
    c, b = post(M, base_trame(U, s(), retard=-5))
    noter("Retard", "retard négatif", "422", c, b, c == 422)

    # ------------------------------------------------------ 7. lecture
    try:
        rej = S.get(B + "/api/measures/rejected?limit=50", timeout=10).json()
        n = sum(1 for r in rej if str(r.get("unit_id", "")).startswith(U))
        noter("Lecture", "GET /api/measures/rejected", "les refus de ce test y figurent", 200, {}, n >= 5,
              f"{n} refus journalisés pour {U}")
    except Exception as e:  # noqa: BLE001
        noter("Lecture", "GET /api/measures/rejected", "liste", None, {"erreur": str(e)}, False)
    for chemin in ("/api/measures/latest", f"/api/units/{U}/history", "/api/measures/history?limit=5"):
        try:
            r = S.get(B + chemin, timeout=10)
            noter("Lecture", f"GET {chemin}", "200", r.status_code, {}, r.status_code == 200)
        except Exception as e:  # noqa: BLE001
            noter("Lecture", f"GET {chemin}", "200", None, {"erreur": str(e)}, False)
    r = S.get(B + "/api/units/INCONNUE-XYZ/history", timeout=10)
    noter("Lecture", "historique d'une unité inconnue", "404", r.status_code, {}, r.status_code == 404)

    # ---------------------------------------------------------- fiche
    now = dt.datetime.now()
    nb_ok = sum(1 for r in RESULTATS if r[4] == "OK")
    sortie = f"resultats_serveur_{now:%Y%m%d_%H%M}.md"
    L = ["# Essais du serveur PyroSentinel", "",
         f"- Date : {now:%d/%m/%Y %H:%M}",
         f"- Serveur : `{B}` (version {h.get('version')})",
         f"- Unités de test : `{U}`, `{U}B`, `{U}K`, `{U}S`",
         f"- Bilan : **{nb_ok} / {len(RESULTATS)} conformes**", "",
         "| Famille | Cas | Attendu | Obtenu | Verdict | Remarque |", "|---|---|---|---|---|---|"]
    for f_, n_, att, obt, v, rem in RESULTATS:
        L.append(f"| {f_} | {n_} | {att} | {obt} | **{v}** | {rem} |")
    with open(sortie, "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")
    print(f"\nBilan : {nb_ok}/{len(RESULTATS)} conformes. Fiche : {sortie}")


if __name__ == "__main__":
    main()
