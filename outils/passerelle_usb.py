#!/usr/bin/env python3
"""
passerelle_usb.py - PyroSentinel, plan B de la démo (Riadil)

Lit les trames JSON envoyées par la B-U585I-IOT02A sur le port série USB
(ST-LINK, 115200 bauds) et les envoie au serveur de Dimitri :
    POST <url>  (par défaut http://127.0.0.1:8000/api/measures)
    en-tête X-Unit-Key si une clé est fournie.

- Une trame = une ligne qui commence par '{'. Les lignes '#' sont des
  messages de la carte (affichés), le reste est ignoré.
- Si le serveur est injoignable, les trames sont gardées (200 max) et
  renvoyées dès qu'il revient.
- Si le câble USB est débranché, la passerelle se reconnecte toute seule.

Installation :  pip install pyserial requests
Exemples :
    python passerelle_usb.py --lister
    python passerelle_usb.py --port COM5
    python passerelle_usb.py --port /dev/ttyACM0 --url https://xxx.onrender.com/api/measures --cle ABC
    python passerelle_usb.py --port - < trames.txt      (sans carte : lit l'entrée standard)
"""
import argparse
import collections
import csv
import datetime as dt
import json
import os
import sys
import time

import requests

try:
    import serial
    import serial.tools.list_ports
except ImportError:  # seulement nécessaire avec une vraie carte
    serial = None

CHAMPS_OBLIGATOIRES = ("unit_id", "mode")   # d'après MeasureInput (main.py v1.2.1)


def horodatage():
    return dt.datetime.now().strftime("%H:%M:%S")


def resume(trame):
    cles = ("seq", "t_air", "h_air", "t_sol", "h_sol", "co_raw", "vent_moy", "err")
    return " ".join(f"{k}={trame.get(k)}" for k in cles if k in trame)


class Passerelle:
    def __init__(self, url, cle, journal, timeout=5.0):
        self.url = url
        self.session = requests.Session()
        self.session.headers["Content-Type"] = "application/json"
        if cle:
            self.session.headers["X-Unit-Key"] = cle
        self.timeout = timeout
        self.attente = collections.deque(maxlen=200)
        self.journal = journal
        self.stats = collections.Counter()
        if journal:
            nouveau = not os.path.exists(journal)
            self._f = open(journal, "a", newline="", encoding="utf-8")
            self._csv = csv.writer(self._f, delimiter=";")
            if nouveau:
                self._csv.writerow(["heure", "seq", "http", "statut", "criticite", "trame"])

    def noter(self, trame, code, statut, crit):
        if self.journal:
            self._csv.writerow([dt.datetime.now().isoformat(timespec="seconds"),
                                trame.get("seq"), code, statut, crit,
                                json.dumps(trame, ensure_ascii=False)])
            self._f.flush()

    def envoyer(self, trame):
        """Renvoie True si le serveur a répondu (même par un refus), False si injoignable."""
        try:
            r = self.session.post(self.url, data=json.dumps(trame), timeout=self.timeout)
        except requests.RequestException as e:
            print(f"[{horodatage()}] serveur injoignable ({e.__class__.__name__}) "
                  f"-> trame seq={trame.get('seq')} mise en attente ({len(self.attente) + 1})")
            self.stats["attente"] += 1
            return False
        try:
            corps = r.json()
        except ValueError:
            corps = {"brut": r.text[:200]}
        statut = corps.get("status", "") if isinstance(corps, dict) else ""
        crit = corps.get("criticite", "") if isinstance(corps, dict) else ""
        if r.ok and statut == "duplicate_ignored":
            self.stats["doublon"] += 1
            print(f"[{horodatage()}] !! seq={trame.get('seq')} IGNORÉE par le serveur (doublon). "
                  "La carte a-t-elle redémarré avec seq=0 ? Voir README.")
        elif r.ok:
            self.stats["ok"] += 1
            print(f"[{horodatage()}] -> {r.status_code} {statut} criticité={crit}")
        else:
            self.stats["refus"] += 1
            print(f"[{horodatage()}] -> REFUS {r.status_code} : {json.dumps(corps, ensure_ascii=False)[:300]}")
        self.noter(trame, r.status_code, statut, crit)
        return True

    def traiter(self, trame):
        # d'abord vider la file d'attente, dans l'ordre
        while self.attente:
            if not self.envoyer(self.attente[0]):
                self.attente.append(trame)
                return
            self.attente.popleft()
        if not self.envoyer(trame):
            self.attente.append(trame)

    def ligne(self, texte):
        texte = texte.strip()
        if not texte:
            return
        if texte.startswith("#"):
            print(f"[{horodatage()}] carte : {texte[1:].strip()}")
            return
        if not texte.startswith("{"):
            print(f"[{horodatage()}] (ignoré) {texte[:120]}")
            return
        try:
            trame = json.loads(texte)
        except json.JSONDecodeError as e:
            print(f"[{horodatage()}] JSON invalide ({e.msg}) : {texte[:120]}")
            self.stats["json_invalide"] += 1
            return
        manquants = [c for c in CHAMPS_OBLIGATOIRES if c not in trame]
        if manquants:
            print(f"[{horodatage()}] attention, champ(s) obligatoire(s) absent(s) : {manquants}")
        print(f"[{horodatage()}] trame : {resume(trame)}")
        self.traiter(trame)


def lignes_serie(port, baud):
    """Générateur de lignes ; se reconnecte si le câble est débranché."""
    if serial is None:
        sys.exit("pyserial manquant : pip install pyserial")
    while True:
        try:
            with serial.Serial(port, baud, timeout=1) as s:
                print(f"[{horodatage()}] connecté à {port} ({baud} bauds)")
                tampon = b""
                while True:
                    tampon += s.read(s.in_waiting or 1)
                    while b"\n" in tampon:
                        brut, tampon = tampon.split(b"\n", 1)
                        yield brut.decode("utf-8", errors="replace")
        except serial.SerialException as e:
            print(f"[{horodatage()}] port {port} indisponible ({e}). Nouvel essai dans 2 s...")
            time.sleep(2)


def main():
    p = argparse.ArgumentParser(description="Passerelle USB -> serveur PyroSentinel")
    p.add_argument("--port", help="COM5, /dev/ttyACM0, ou '-' pour l'entrée standard")
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--url", default=os.environ.get("PYRO_URL", "http://127.0.0.1:8000/api/measures"))
    p.add_argument("--cle", default=os.environ.get("PYRO_UNIT_KEY"),
                   help="valeur de l'en-tête X-Unit-Key (ou variable PYRO_UNIT_KEY)")
    p.add_argument("--journal", default="journal_passerelle.csv",
                   help="fichier CSV des envois ('' pour désactiver)")
    p.add_argument("--lister", action="store_true", help="liste les ports série et quitte")
    a = p.parse_args()

    if a.lister:
        if serial is None:
            sys.exit("pyserial manquant : pip install pyserial")
        for port in serial.tools.list_ports.comports():
            print(f"{port.device:15} {port.description}")
        return
    if not a.port:
        p.error("--port obligatoire (ou --lister pour voir les ports)")

    gw = Passerelle(a.url, a.cle, a.journal or None)
    print(f"Envoi vers {a.url}" + (" avec X-Unit-Key" if a.cle else " (sans X-Unit-Key)"))
    source = sys.stdin if a.port == "-" else lignes_serie(a.port, a.baud)
    try:
        for ligne in source:
            gw.ligne(ligne)
        # fin de l'entrée standard : dernier essai pour la file d'attente
        while gw.attente and gw.envoyer(gw.attente[0]):
            gw.attente.popleft()
    except KeyboardInterrupt:
        pass
    print(f"\nBilan : {dict(gw.stats)} ; en attente non envoyées : {len(gw.attente)}")


if __name__ == "__main__":
    main()
