import argparse
import json
import random
import sys
import time
import urllib.error
import urllib.parse
import urllib.request


class PyroClient:
    def __init__(self, base_url: str):
        self.base_url = base_url.rstrip("/")

    def request(self, method: str, path: str, payload=None, headers=None):
        url = f"{self.base_url}{path}"
        req_headers = {"Content-Type": "application/json"}
        if headers:
            req_headers.update(headers)

        data = None
        if payload is not None:
            data = json.dumps(payload).encode("utf-8")

        req = urllib.request.Request(url, data=data, headers=req_headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=10) as resp:
                raw = resp.read().decode("utf-8")
                return resp.status, json.loads(raw) if raw else {}
        except urllib.error.HTTPError as e:
            raw = e.read().decode("utf-8", errors="replace")
            try:
                body = json.loads(raw)
            except Exception:
                body = {"raw": raw}
            return e.code, body
        except urllib.error.URLError as e:
            print(f"[ERREUR RÉSEAU] Impossible de joindre {url} : {e.reason}")
            sys.exit(1)


def print_step(title: str):
    print(f"\n{'=' * 72}")
    print(f"TEST : {title}")
    print(f"{'=' * 72}")


def assert_status(actual: int, expected: int, label: str, body=None):
    if actual == expected:
        print(f"  [OK] {label} -> HTTP {actual}")
    else:
        print(f"  [ECHEC] {label} -> Attendu HTTP {expected}, reçu HTTP {actual} | Réponse: {body}")
        raise AssertionError(f"{label} failed ({actual} != {expected})")


def run_api_tests(client: PyroClient):
    print("\n>>> DÉMARRAGE DE LA BATTERIE DE TESTS DE L'API PYROSENTINEL <<<")
    run_id = random.randint(1000, 9999)
    unit_balise = f"PU-T{run_id % 100:02d}"
    unit_sonde = f"PU-S{(run_id + 1) % 100:02d}"
    unit_key = f"secret-key-{run_id}"
    fw_version = "1.3.0-test"

    # 1. Healthcheck
    print_step("1. Vérification de santé du serveur (GET /api/health)")
    status, body = client.request("GET", "/api/health")
    assert_status(status, 200, "Healthcheck", body)
    print(f"  Serveur actif : version={body.get('version')}, seuil_retard={body.get('retard_threshold_s')}s")

    # 2. Boot d'une balise avec X-Unit-Key et X-Fw
    print_step(f"2. Démarrage d'une balise ({unit_balise}) via POST /api/units/boot")
    status, body = client.request(
        "POST",
        "/api/units/boot",
        payload={
            "v": 1,
            "unit_id": unit_balise,
            "fw": fw_version,
            "lat": 43.1365,
            "lon": 5.9321,
        },
        headers={"X-Unit-Key": unit_key, "X-Fw": fw_version},
    )
    assert_status(status, 200, "Boot balise", body)

    # 3. Association GPS via QR code (POST /api/units/associate)
    print_step(f"3. Association GPS par scan QR (POST /api/units/associate)")
    status, body = client.request(
        "POST",
        "/api/units/associate",
        payload={
            "unit_id": unit_balise,
            "lat": 43.1370,
            "lon": 5.9330,
            "accuracy": 4.5,
        },
    )
    assert_status(status, 200, "Association GPS QR", body)

    # 4. Envoi d'une mesure normale BALISE (niveau VERT, sans lat/lon dans la trame)
    print_step("4. Mesure normale BALISE -> Niveau VERT attendu (sans lat/lon dans le JSON)")
    seq_base = run_id * 10
    status, body = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_balise,
            "seq": seq_base + 1,
            "mode": "BALISE",
            "t_sol": 22.4,
            "t_sol_prof": 19.8,
            "h_sol": 38,
            "t_air": 21.0,
            "h_air": 55,
            "co_raw": 380,
            "co_age": 60,
            "vent_moy": 11.2,
            "vent_rafale": 18.5,
            "batt": 94,
            "err": 0,
        },
        headers={"X-Unit-Key": unit_key, "X-Fw": fw_version},
    )
    assert_status(status, 201, "Mesure BALISE VERT", body)
    assert body.get("criticite") == "VERT", f"Criticité attendue VERT, reçue {body.get('criticite')}"
    assert body["data"]["lat"] == 43.1370, "La position GPS enregistrée de la balise doit être complétée"
    print(f"  Criticité={body['criticite']} | Position complétée=({body['data']['lat']}, {body['data']['lon']})")

    # 5. Test anti-doublon (même unit_id et même seq)
    print_step("5. Test anti-doublon (renvoi du même seq)")
    status, body = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_balise,
            "seq": seq_base + 1,
            "mode": "BALISE",
            "t_sol": 22.4,
            "t_air": 21.0,
            "err": 0,
        },
        headers={"X-Unit-Key": unit_key},
    )
    assert_status(status, 201, "Doublon ignoré", body)
    assert body.get("status") == "duplicate_ignored", f"Statut attendu duplicate_ignored, reçu {body}"
    print("  [OK] Doublon correctement détecté et ignoré.")

    # 6. Test du champ 'retard' (< 30s ignoré vs >= 30s pris en compte)
    print_step("6. Test du seuil de retard (12s ignoré vs 120s appliqué)")
    status, body_short = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_balise,
            "seq": seq_base + 2,
            "mode": "BALISE",
            "t_sol": 23.1,
            "t_sol_prof": 20.1,
            "t_air": 21.5,
            "co_raw": 410,
            "batt": 93,
            "err": 0,
            "retard": 12,
        },
        headers={"X-Unit-Key": unit_key},
    )
    assert_status(status, 201, "Retard court (12s)", body_short)
    assert body_short["data"]["retard"] is None, "Un retard < 30s doit être ignoré (None)"

    status, body_long = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_balise,
            "seq": seq_base + 3,
            "mode": "BALISE",
            "t_sol": 24.0,
            "t_sol_prof": 21.0,
            "t_air": 22.0,
            "co_raw": 430,
            "batt": 93,
            "err": 0,
            "retard": 120,
        },
        headers={"X-Unit-Key": unit_key},
    )
    assert_status(status, 201, "Retard long (120s)", body_long)
    assert body_long["data"]["retard"] == 120, "Un retard >= 30s doit être conservé"
    print(f"  Reçu à {body_long['data']['received_at']} -> Horodatage mesure recalculé : {body_long['data']['timestamp']}")

    # 7. Test capteur en panne (err bitmask + valeurs null) et criticité JAUNE
    print_step("7. Test panne capteur (err=10 -> humidité sol + MQ-7) & niveau JAUNE")
    status, body = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_balise,
            "seq": seq_base + 4,
            "mode": "BALISE",
            "t_sol": 52.0,         # >= 50°C -> déclenche JAUNE
            "t_sol_prof": 48.0,
            "h_sol": None,         # bit 2 (2)
            "t_air": 36.5,
            "h_air": 30,
            "co_raw": None,        # bit 3 (8) -> err = 2 + 8 = 10
            "co_age": None,
            "vent_moy": 19.0,
            "vent_rafale": 31.0,
            "batt": 88,
            "err": 10,
        },
        headers={"X-Unit-Key": unit_key},
    )
    assert_status(status, 201, "Panne capteur + JAUNE", body)
    assert body.get("criticite") == "JAUNE", f"Criticité attendue JAUNE, reçue {body.get('criticite')}"
    print(f"  Criticité={body['criticite']} | err={body['data']['err']}")

    # 8. Test mode SONDE (avec lat/lon ajoutés par le téléphone + alerte ROUGE thermocouple K)
    print_step(f"8. Test mode SONDE ({unit_sonde}) + Alerte ROUGE (t_sol_prof=135°C)")
    status, body = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_sonde,
            "seq": 1,
            "mode": "SONDE",
            "lat": 43.1395,
            "lon": 5.9362,
            "t_sol": 64.0,
            "t_sol_prof": 135.0,   # Feu couvant profond -> ROUGE
            "h_sol": 12,
            "t_air": 44.0,
            "h_air": 22,
            "co_raw": 1650,
            "co_age": 5,
            "vent_moy": 24.0,
            "vent_rafale": 42.0,
            "batt": 79,
            "err": 0,
        },
        headers={"X-Fw": "1.3.0-ble"},
    )
    assert_status(status, 201, "Mesure SONDE ROUGE", body)
    assert body.get("criticite") == "ROUGE", f"Criticité attendue ROUGE, reçue {body.get('criticite')}"
    print(f"  Criticité={body['criticite']} | Mode={body['data']['mode']}")

    # 9. Test des rejets 4xx (401 clé invalide et 422 mode invalide)
    print_step("9. Test des erreurs 4xx et vérification du journal /api/measures/rejected")
    status_401, body_401 = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_balise,
            "seq": seq_base + 5,
            "mode": "BALISE",
            "t_air": 20.0,
            "err": 0,
        },
        headers={"X-Unit-Key": "MAUVAISE-CLE"},
    )
    assert_status(status_401, 401, "Rejet clé invalide (401)", body_401)

    status_422, body_422 = client.request(
        "POST",
        "/api/measures",
        payload={
            "unit_id": unit_balise,
            "seq": seq_base + 6,
            "mode": "INCONNU",
            "err": 0,
        },
        headers={"X-Unit-Key": unit_key},
    )
    assert_status(status_422, 422, "Rejet mode invalide (422)", body_422)

    status_rej, rejected_list = client.request("GET", "/api/measures/rejected?limit=5")
    assert_status(status_rej, 200, "Lecture des trames rejetées", rejected_list)
    print(f"  Nombre de rejets récents enregistrés : {len(rejected_list)}")
    if rejected_list:
        print(f"  Dernier rejet loggué : [{rejected_list[0].get('unit_id')}] {rejected_list[0].get('reason')}")

    # 10. Vérification lecture historique & latest
    print_step("10. Vérification des endpoints de lecture (latest & history)")
    status_lat, latest_list = client.request("GET", "/api/measures/latest")
    assert_status(status_lat, 200, "GET /api/measures/latest")
    status_hist, hist_list = client.request("GET", f"/api/measures/history?unit_id={urllib.parse.quote(unit_balise)}&limit=10")
    assert_status(status_hist, 200, "GET /api/measures/history")
    print(f"  Unités actives={len(latest_list)} | Mesures trouvées pour {unit_balise}={len(hist_list)}")

    print("\n>>> TOUS LES TESTS ONT RÉUSSI AVEC SUCCÈS ! <<<\n")


def run_live_simulation(client: PyroClient, interval_s: float = 4.0):
    """
    Simule en continu :
    - PU-01 : Balise fixe calme (VERT)
    - PU-02 : Balise fixe en montée progressive de température/CO (VERT -> JAUNE -> ROUGE -> retour VERT)
    - PU-03 : Sonde mobile qui se déplace sur la carte avec le téléphone
    """
    print("\n>>> SIMULATION TEMPS RÉEL (Ctrl+C pour arrêter) <<<")
    print("Ouvre index.html dans ton navigateur pour voir les marqueurs et alertes en direct.\n")

    units = [
        {
            "unit_id": "PU-01",
            "mode": "BALISE",
            "key": "key-pu-01",
            "fw": "1.3.0",
            "lat": 43.1350,
            "lon": 5.9300,
            "seq": int(time.time()) % 100000,
            "batt": 96,
        },
        {
            "unit_id": "PU-02",
            "mode": "BALISE",
            "key": "key-pu-02",
            "fw": "1.3.0",
            "lat": 43.1410,
            "lon": 5.9380,
            "seq": int(time.time()) % 100000,
            "batt": 84,
        },
        {
            "unit_id": "PU-03",
            "mode": "SONDE",
            "key": "key-pu-03",
            "fw": "1.3.0-ble",
            "lat": 43.1320,
            "lon": 5.9420,
            "seq": int(time.time()) % 100000,
            "batt": 73,
        },
    ]

    # Déclaration au boot + position fixe des balises
    for u in units:
        client.request(
            "POST",
            "/api/units/boot",
            payload={"v": 1, "unit_id": u["unit_id"], "fw": u["fw"], "lat": u["lat"], "lon": u["lon"]},
            headers={"X-Unit-Key": u["key"], "X-Fw": u["fw"]},
        )
        if u["mode"] == "BALISE":
            client.request(
                "POST",
                f"/api/units/{u['unit_id']}/location",
                payload={"lat": u["lat"], "lon": u["lon"]},
            )

    cycle = 0
    try:
        while True:
            cycle += 1
            for u in units:
                u["seq"] += 1
                u["batt"] = max(10, u["batt"] - (1 if cycle % 15 == 0 else 0))

                if u["unit_id"] == "PU-01":
                    # Balise stable (VERT)
                    t_air = round(random.uniform(19.0, 23.0), 1)
                    t_sol = round(random.uniform(20.0, 24.0), 1)
                    t_sol_prof = round(random.uniform(18.0, 21.0), 1)
                    co_raw = random.randint(320, 480)
                    err = 0
                    lat, lon = None, None  # Le serveur complète automatiquement la position de la balise

                elif u["unit_id"] == "PU-02":
                    # Scénario évolutif sur 12 cycles : calme -> chauffe -> alerte rouge -> refroidissement
                    phase = cycle % 12
                    if phase in (4, 5, 10):
                        # JAUNE
                        t_air = round(random.uniform(41.0, 46.0), 1)
                        t_sol = round(random.uniform(51.0, 58.0), 1)
                        t_sol_prof = round(random.uniform(76.0, 95.0), 1)
                        co_raw = random.randint(850, 1150)
                    elif phase in (6, 7, 8, 9):
                        # ROUGE
                        t_air = round(random.uniform(56.0, 65.0), 1)
                        t_sol = round(random.uniform(72.0, 85.0), 1)
                        t_sol_prof = round(random.uniform(125.0, 160.0), 1)
                        co_raw = random.randint(1550, 2200)
                    else:
                        # VERT
                        t_air = round(random.uniform(21.0, 26.0), 1)
                        t_sol = round(random.uniform(22.0, 28.0), 1)
                        t_sol_prof = round(random.uniform(20.0, 25.0), 1)
                        co_raw = random.randint(380, 550)
                    err = 0
                    lat, lon = None, None

                else:
                    # PU-03 : Mode SONDE mobile (le téléphone ajoute sa position GPS à chaque point)
                    u["lat"] = round(u["lat"] + random.uniform(-0.0005, 0.0005), 6)
                    u["lon"] = round(u["lon"] + random.uniform(-0.0005, 0.0005), 6)
                    t_air = round(random.uniform(20.0, 25.0), 1)
                    t_sol = round(random.uniform(21.0, 27.0), 1)
                    t_sol_prof = None  # Exemple : sonde mobile sans thermocouple K profond
                    co_raw = None      # Exemple Q5 : MQ-7 non chauffé en mode SONDE rapide
                    err = 0
                    lat, lon = u["lat"], u["lon"]

                payload = {
                    "unit_id": u["unit_id"],
                    "seq": u["seq"],
                    "mode": u["mode"],
                    "lat": lat,
                    "lon": lon,
                    "t_sol": t_sol,
                    "t_sol_prof": t_sol_prof,
                    "h_sol": random.randint(25, 45),
                    "t_air": t_air,
                    "h_air": random.randint(40, 65),
                    "co_raw": co_raw,
                    "co_age": random.randint(10, 240) if co_raw is not None else None,
                    "vent_moy": round(random.uniform(5.0, 22.0), 1),
                    "vent_rafale": round(random.uniform(12.0, 35.0), 1),
                    "batt": u["batt"],
                    "err": err,
                }

                # Simule occasionnellement une trame envoyée en retard (45s) sur PU-01
                if u["unit_id"] == "PU-01" and cycle % 7 == 0:
                    payload["retard"] = 45

                status, resp = client.request(
                    "POST",
                    "/api/measures",
                    payload=payload,
                    headers={"X-Unit-Key": u["key"], "X-Fw": u["fw"]},
                )
                crit = resp.get("criticite", "ERR")
                retard_info = f" | retard={payload['retard']}s" if "retard" in payload else ""
                print(
                    f"[Cycle {cycle:02d}] {u['unit_id']} ({u['mode']}) seq={u['seq']} -> "
                    f"HTTP {status} | {crit:5s} | T_air={t_air}°C T_sol={t_sol}°C CO={co_raw}{retard_info}"
                )

            print("-" * 72)
            time.sleep(interval_s)
    except KeyboardInterrupt:
        print("\nSimulation arrêtée par l'utilisateur.")


def main():
    parser = argparse.ArgumentParser(description="Simulateur et banc de test API PyroSentinel")
    parser.add_argument(
        "--url",
        default="http://127.0.0.1:8000",
        help="URL de base du backend FastAPI (défaut: http://127.0.0.1:8000)",
    )
    parser.add_argument(
        "--tests",
        action="store_true",
        help="Exécute la batterie de tests automatisés des commandes API",
    )
    parser.add_argument(
        "--live",
        action="store_true",
        help="Lance une simulation continue de balises et sondes",
    )
    parser.add_argument(
        "--all",
        action="store_true",
        help="Exécute d'abord les tests puis la simulation continue",
    )
    parser.add_argument(
        "--interval",
        type=float,
        default=4.0,
        help="Intervalle en secondes entre chaque cycle en mode --live (défaut: 4.0s)",
    )

    args = parser.parse_args()
    client = PyroClient(args.url)

    # Si aucun drapeau n'est passé, on exécute --all par défaut
    run_tests_flag = args.tests or args.all or (not args.tests and not args.live and not args.all)
    run_live_flag = args.live or args.all

    if run_tests_flag:
        run_api_tests(client)
    if run_live_flag:
        run_live_simulation(client, interval_s=args.interval)


if __name__ == "__main__":
    main()