#!/usr/bin/env python3
"""
essais_trames.py - PyroSentinel : 4 trames de test contre le serveur (tâche 4)

Envoie, dans l'ordre :
  1. une trame correcte
  2. une trame sans champ obligatoire ("mode", requis par MeasureInput)
  3. deux fois la même trame (même unit_id, même seq)
  4. une trame err = 6 (bits 1 et 2 : air et humidité du sol) avec t_air,
     h_air et h_sol à null
  + bonus : une trame correcte avec une mauvaise X-Unit-Key

puis écrit une fiche Markdown avec, pour chaque cas, l'attendu, l'obtenu
et un verdict. Les seq partent de l'heure courante : on peut relancer le
script sans créer de faux doublons.

    pip install requests
    python essais_trames.py --url http://127.0.0.1:8000 --cle MA_CLE
"""
import argparse
import copy
import datetime as dt
import json
import os
import time

import requests

UNIT = "PU-TEST"


def trame_base(seq):
    return {
        "unit_id": UNIT, "seq": seq, "mode": "BALISE",
        "lat": 43.1206, "lon": 5.9393,
        "t_sol": 21.5, "h_sol": 34, "t_air": 18.2, "h_air": 61,
        "co_raw": 412, "co_age": 240, "vent_moy": 12.4, "vent_rafale": 21.0,
        "batt": 87, "err": 0,
    }


def poster(url, cle, trame):
    h = {"Content-Type": "application/json"}
    if cle is not None:
        h["X-Unit-Key"] = cle
    try:
        r = requests.post(url, data=json.dumps(trame), headers=h, timeout=10)
    except requests.RequestException as e:
        return None, {"erreur_reseau": str(e)}
    try:
        return r.status_code, r.json()
    except ValueError:
        return r.status_code, {"brut": r.text[:300]}


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--url", default=os.environ.get("PYRO_BASE", "http://127.0.0.1:8000"),
                   help="adresse du serveur, sans /api/measures")
    p.add_argument("--cle", default=os.environ.get("PYRO_UNIT_KEY", "CLE-DEMO"))
    p.add_argument("--sortie", default=None)
    a = p.parse_args()
    base = a.url.rstrip("/")
    url = base + "/api/measures"

    try:
        sante = requests.get(base + "/api/health", timeout=10).json()
    except Exception as e:  # noqa: BLE001
        sante = {"erreur": str(e)}

    s0 = int(time.time())
    cas = []

    # 1. correcte
    t1 = trame_base(s0)
    c, b = poster(url, a.cle, t1)
    ok = c is not None and 200 <= c < 300 and b.get("status") == "success"
    cas.append(("1. Trame correcte", t1, "2xx, mesure enregistrée", c, b,
                "CONFORME" if ok else "NON CONFORME", ""))

    # 2. champ obligatoire manquant
    t2 = trame_base(s0 + 1)
    del t2["mode"]
    c, b = poster(url, a.cle, t2)
    ok = c is not None and 400 <= c < 500
    cas.append(("2. Champ obligatoire manquant (mode)", t2, "4xx (refus), rien en base", c, b,
                "CONFORME" if ok else "NON CONFORME", ""))

    # 3. seq en double
    t3 = trame_base(s0 + 2)
    c1, b1 = poster(url, a.cle, t3)
    c, b = poster(url, a.cle, copy.deepcopy(t3))
    ok = b1.get("status") == "success" and (b.get("status") == "duplicate_ignored" or c == 409)
    rem3 = ""
    if ok and c is not None and 200 <= c < 300:
        rem3 = (f"Doublon détecté mais répondu en {c} (pas 409) : la carte ne peut le "
                "distinguer que par le champ status.")
    cas.append(("3. seq en double (2e envoi)", t3,
                "1er envoi enregistré, 2e ignoré (409 ou statut doublon)", c, b,
                "CONFORME" if ok else "NON CONFORME",
                f"1er envoi : HTTP {c1} {json.dumps(b1, ensure_ascii=False)[:150]}. {rem3}"))

    # 4. err = 6, champs à null
    t4 = trame_base(s0 + 3)
    t4.update({"err": 6, "t_air": None, "h_air": None, "h_sol": None})
    c, b = poster(url, a.cle, t4)
    data = b.get("data", {}) if isinstance(b, dict) else {}
    nulls = all(data.get(k) is None for k in ("t_air", "h_air", "h_sol")) if data else False
    ok = c is not None and 200 <= c < 300 and nulls and data.get("err") == 6
    rem4 = ""
    if ok:
        rem4 = (f"Criticité calculée : {b.get('criticite')}. Attention : le moteur de règles "
                "remplace null par 0 ; une sonde en panne peut donc afficher VERT.")
    cas.append(("4. err = 6, t_air / h_air / h_sol à null", t4,
                "2xx, null conservés (pas 0), err = 6 stocké", c, b,
                "CONFORME" if ok else "NON CONFORME", rem4))

    # bonus. mauvaise clé
    t5 = trame_base(s0 + 4)
    c, b = poster(url, "MAUVAISE-CLE", t5)
    ok = c in (401, 403)
    cas.append(("Bonus. X-Unit-Key invalide", t5, "401 ou 403", c, b,
                "CONFORME" if ok else "NON CONFORME",
                "" if ok else "Le serveur accepte la trame : la clé n'est pas vérifiée."))

    # ---- fiche Markdown ----
    maintenant = dt.datetime.now()
    sortie = a.sortie or f"resultats_trames_{maintenant:%Y%m%d_%H%M}.md"
    L = [f"# Essais trames : réponses du serveur", "",
         f"- Date : {maintenant:%d/%m/%Y %H:%M}",
         f"- Serveur : `{base}` ; /api/health : `{json.dumps(sante, ensure_ascii=False)}`",
         f"- unit_id d'essai : `{UNIT}`, seq de départ : {s0}", "",
         "| Cas | Attendu | Obtenu (HTTP / status) | Verdict |", "|---|---|---|---|"]
    for nom, _t, att, c, b, v, _r in cas:
        st = b.get("status", b.get("detail", "")) if isinstance(b, dict) else ""
        if isinstance(st, list):
            st = "; ".join(f"{'.'.join(map(str, d.get('loc', [])))} : {d.get('msg')}" for d in st)
        L.append(f"| {nom} | {att} | {c} / {str(st)[:80]} | **{v}** |")
    L += ["", "## Détail", ""]
    for nom, t, att, c, b, v, rem in cas:
        L += [f"### {nom}", "", "Trame envoyée :", "```json", json.dumps(t, ensure_ascii=False), "```",
              f"Réponse : HTTP {c}", "```json", json.dumps(b, ensure_ascii=False, indent=1)[:1200], "```"]
        if rem:
            L += [f"> {rem}"]
        L += [""]
    with open(sortie, "w", encoding="utf-8") as f:
        f.write("\n".join(L))

    for nom, _t, _a, c, _b, v, _r in cas:
        print(f"{v:13} HTTP {c}  {nom}")
    print(f"\nFiche écrite : {sortie}")


if __name__ == "__main__":
    main()
