# PyroSentinel : guide de fonctionnement (partie carte et capteurs)

Comment lancer, utiliser et dépanner la partie carte de PyroSentinel.
Le détail de ce qui a été fait et pourquoi est dans [RECAP_RIADIL.md](RECAP_RIADIL.md).

## 1. Vue d'ensemble

```
                      Mode A : USB (plan B, fonctionne)
Carte B-U585 ──USB/COM──> passerelle_usb.py (PC) ──HTTP──> serveur ──> PyroMap

                      Mode B : Wi-Fi (shield, fonctionne depuis le 17/12)
Carte B-U585 ──SPI──> shield ST67 ──Wi-Fi──> partage de connexion ──> serveur ──> PyroMap
```

| Élément | Rôle | Où |
|---|---|---|
| `PyroSentinel_Demo` | lit le capteur, envoie une trame JSON toutes les 5 s par USB | `firmware/PyroSentinel_Demo` |
| `PyroSentinel_WiFi` | lit le capteur et envoie la trame en Wi-Fi toutes les 5 s (+ console de test ST) | `firmware/PyroSentinel_WiFi` |
| `ST67_Pont` | outil de mise à jour du module Wi-Fi | `firmware/ST67_Pont` |
| `passerelle_usb.py` | USB → serveur | `outils/` |
| `essais_trames.py` | 4 trames de test contre le serveur | `outils/` |
| `essais_serveur.py` | 46 essais de l'API du serveur v1.3.0 | `outils/` |
| Serveur + PyroMap | reçoit, stocke, affiche | racine du dépôt (`main.py`, `index.html`) |

## 2. Matériel et logiciels

- Carte **B-U585I-IOT02A**, câble USB sur le connecteur **ST-LINK**.
- Shield **X-NUCLEO-67W61M1** sur le connecteur Arduino (mode B), cavaliers JP1 et JP2 en place.
- **STM32CubeIDE** et **STM32CubeMX**, avec les packs **X-CUBE-ST67W61 1.3.0** et **X-CUBE-FREERTOS** (mode B).
- **Python 3** et **Tera Term** (ou tout terminal série).

## 3. Lancer le serveur et PyroMap

Dans le dossier du dépôt (PowerShell) :

```powershell
python -m venv .venv
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass   # si l'activation est bloquée
.venv\Scripts\activate
pip install -r requirements.txt requests pyserial
uvicorn main:app --host 0.0.0.0 --port 8000 --reload
```

Dans un 2e terminal (même activation) : `python -m http.server 5500`

| Vérification | Attendu |
|---|---|
| `http://localhost:8000/api/health` | `{"status":"ok", ...}` |
| `http://localhost:5500/index.html` | carte PyroMap, badge « Connecté (Temps Réel) » |

## 4. Mode A : démo USB

### Ouvrir et flasher
1. CubeIDE → *File → Import → Existing Projects into Workspace* → `firmware/PyroSentinel_Demo`.
2. Ouvrir le `.ioc` → *Generate Code* (recrée les pilotes), puis Build et **Run**.

### Lancer la passerelle
```powershell
.venv\Scripts\python.exe outils\passerelle_usb.py --lister          # repérer le port STLink (ex. COM3)
.venv\Scripts\python.exe outils\passerelle_usb.py --port COM3
```
Options : `--url http://<serveur>/api/measures`, `--cle <X-Unit-Key>`.

### Ce qu'on doit voir
```
carte : PyroSentinel demo HTS221 - demarrage
trame : seq=… t_air=34.6 h_air=38 t_sol=None … err=29
-> 201 success criticité=VERT
```
- `err = 29` : seuls les capteurs de l'air répondent, les autres sont absents, donc à `null`.
- Le point **PU-01** apparaît sur PyroMap (ISEN Toulon).
- Le HTS221 lit ~10 °C de trop : il est chauffé par la carte. C'est normal en démo.

### Tester le serveur
```powershell
.venv\Scripts\python.exe outils\essais_trames.py --url http://localhost:8000
```
Attendu : 4 cas CONFORMES (201, 422, doublon ignoré, null conservés), plus une fiche `resultats_trames_*.md`.

## 5. Mode B : Wi-Fi avec le shield

### Préparer les réglages (une seule fois)
1. Copier `Appli/App/pyro_config_exemple.h` en `Appli/App/pyro_config.h` (sans ce fichier, le build échoue).
2. Remplir le nom du réseau, le mot de passe, l'**IP du PC** qui fait tourner le serveur (`ipconfig` → Adresse IPv4 de la carte Wi-Fi, ex. `172.20.10.4`) et la période.
3. `pyro_config.h` n'est **jamais** versionné (`.gitignore`).

Sur le PC : être connecté au **même** partage de connexion, lancer uvicorn avec `--host 0.0.0.0`, et autoriser le port 8000 dans le pare-feu Windows (règle entrante TCP 8000, tous profils).

### Flasher
Import `firmware/PyroSentinel_WiFi` → ouvrir le `.ioc` → *Generate Code* → Build → **Run**.

### Envoi automatique
Après RESET, sans rien taper, la console affiche :
```
[pyro] connexion au Wi-Fi "<nom>"...
[pyro] Wi-Fi OK, adresse IP obtenue
[pyro] envoi Wi-Fi vers http://<IP>:8000/api/measures toutes les 5000 ms
[pyro] seq=… -> HTTP 201 success VERT
```
LED verte à chaque 201, rouge sinon. Le terminal uvicorn affiche `<IP de la carte> - "POST /api/measures HTTP/1.1" 201 Created`.
Le déroulé complet de la démo est dans [PROTOCOLE_TESTS_WIFI.md](PROTOCOLE_TESTS_WIFI.md).

### Console (Tera Term)
| Réglage | Valeur |
|---|---|
| Port / vitesse | COM3, **921600**, 8N1 |
| Réception / Émission | **LF** / **CR** |
| Écho local | **désactivé** |

Appuyer sur RESET : la console affiche « Host info », « ST67W6X info » (**SDK Version 2.0.106**), puis `ready`.

### Commandes utiles
| Commande | Effet |
|---|---|
| `help` | liste des commandes |
| `info` | versions carte et module |
| `wifi_scan` | réseaux visibles (2,4 GHz) |
| `wifi_sta_connect <SSID> <mot_de_passe>` | connexion |
| `wifi_sta_state` / `net_sta_ip` | état, adresse IP |
| `ping 8.8.8.8` | test Internet |
| `wifi_sta_disconnect` | déconnexion |

### Partage de connexion iPhone
- Nom **sans emoji ni espace** : Réglages → Général → Informations → Nom.
- **« Optimiser la compatibilité »** activé : 2,4 GHz, la seule bande du module.
- Garder l'écran *Partage de connexion* ouvert pendant la connexion.
- Ne jamais écrire le mot de passe dans le code versionné.

Résultat validé le 15/12 : connexion OK, IP `172.20.10.10`, ping 4/4. Le 17/12 : envoi HTTP 201 toutes les 5 s.

## 5 bis. Mise en service par Bluetooth (BLE)

Depuis le 23/12, la carte **n'envoie rien au démarrage** : elle se rend visible en Bluetooth sous le nom `PYRO-PU-01` et attend d'être activée par le téléphone. La commande `ACTIVER` lance le mode BALISE (mesure et envoi Wi-Fi périodique, section 5).

| Élément | UUID | Rôle |
|---|---|---|
| Service « PyroSentinel » | `FF00` | |
| Statut | `FF01` | lecture + notification : la carte répond au téléphone |
| Commande | `FF02` | écriture : le téléphone envoie une commande texte |

| Commande (écrite dans FF02, en UTF-8) | Effet | Réponse sur FF01 |
|---|---|---|
| `ACTIVER` | lance le mode BALISE | `OK ACTIVE (BALISE, 5 s)` |
| `ETAT` | | `ETAT actif=… admin=… periode=…s http=…` |
| `MESURE` | mesure et envoi immédiats (unité activée) | `OK MESURE` |
| `ADMIN <code>` | mode admin (code `PYRO_ADMIN_CODE` de `pyro_config.h`) | `OK ADMIN` / `ERR CODE` |
| `PERIODE=<s>` | période d'envoi, 5 à 3600 s (**admin**) | `OK PERIODE … s` / `ERR ADMIN REQUIS` |
| `FIN` | quitte le mode admin (aussi à la déconnexion) | `OK FIN ADMIN` |

**Tester avec nRF Connect** (iPhone ou Android) :
1. Build + Run ; Tera Term affiche `[ble] visible sous le nom "PYRO-PU-01"…`.
2. Scanner → `PYRO-PU-01` → *Connect* → service `FF00`.
3. S'abonner à `FF01` (flèches vers le bas) : réception de `PRET PYRO-PU-01 actif=0`.
4. Écrire dans `FF02` (flèche vers le haut, format UTF-8) : `ETAT`, `ADMIN 1234`, `PERIODE=60`, `ACTIVER`, `MESURE`.

Les commandes reçues et les réponses apparaissent aussi dans Tera Term (`[ble] <- …`, `[ble] -> …`).
Dans la console, les commandes `ble_*` restent disponibles pour les essais manuels (les données de `ble_send_notif` s'écrivent en hexadécimal).

Limites actuelles : réglages non enregistrés en flash (perdus au reset), code admin en clair (pas encore d'appairage sécurisé), UUID 16 bits de prototype. Le PC qui fait tourner le serveur doit être sur le **même réseau** que la carte.

## 6. Mettre à jour un module Wi-Fi (seulement si nécessaire)

**Quand :** blocage après « Host info », et le débogueur montre `spi_header_validate()` avec `magic = 0x5501` (21761). Le module a un logiciel trop ancien. **Le module actuel est déjà à jour.**

1. Flasher `firmware/ST67_Pont` (la carte devient un pont PC ↔ module).
2. Dans les deux fichiers de config des outils ST, mettre `speed_uart_boot = 2000000` (voir RECAP, étape 3).
3. Dans `…\X-CUBE-ST67W61\1.3.0\Projects\ST67W6X_Scripts\Binaries`, appuyer sur RESET, puis lancer la lecture, puis la mise à jour (commandes dans RECAP, étape 3).
4. Attendu : `[All Success]`. Reflasher ensuite `PyroSentinel_WiFi`.

Ne pas débrancher la carte ni appuyer sur RESET pendant l'écriture.

## 7. Dépannage

| Symptôme | Cause probable | Solution |
|---|---|---|
| `Activate.ps1 … exécution de scripts désactivée` | sécurité PowerShell | `Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass` |
| `can't open file … passerelle_usb.py` | mauvais dossier | `cd` dans le dossier du dépôt |
| `port COMx indisponible` / `FileNotFoundError` | mauvais numéro de port | `--lister`, prendre le port **STLink** |
| Port refusé / accès refusé | port ouvert ailleurs (Tera Term, CubeIDE) | fermer l'autre programme |
| Rien n'arrive dans la passerelle | carte en pause dans le débogueur | Terminate dans CubeIDE, puis RESET |
| `!! … IGNORÉE … doublon` | `seq` déjà vu par le serveur | redémarrer avec RNG activé (seq aléatoire) ou vider la base |
| `err=31`, `t_air=null` | HTS221 muet | vérifier I2C2 sur PH4/PH5 |
| Texte en escalier / lettres doublées | réglages Tera Term | Réception LF, Émission CR, écho local décoché |
| Build : `'USER_BUTTON_Pin' undeclared` | étiquette de broche | PC13 : label `USER_BUTTON` (majuscules) |
| Console vide après « Host info » | `MX_SPI1_Init()` non appelée, ou module pas à jour | vérifier `main.c`, sinon section 6 |
| `WLAN_FW_SCAN_NO_BSSID_AND_CHANNEL` | réseau introuvable | nom exact, 2,4 GHz, pas d'emoji, écran iPhone ouvert |
| `Wi-Fi connect timeouted` | réseau en 5 GHz ou mot de passe faux | « Optimiser la compatibilité », vérifier le mot de passe |
| Outil ST : `SHAKEHAND FAIL` | vitesse de poignée de main | `speed_uart_boot = 2000000`, RESET avant la commande |
| Build : `pyro_config.h: No such file` | réglages non créés | copier `pyro_config_exemple.h` en `pyro_config.h` |
| Console : `ble_device_name: command not found` | commande absente du niveau de console compilé (`SHELL_CMD_LEVEL 0`) | le nom est donné par le code (`PYRO_BLE_NOM`) |
| La carte n'envoie rien au démarrage | normal depuis le 23/12 : attente de la commande BLE `ACTIVER` | voir section 5 bis |
| `[pyro] … echec reseau (-2)` | serveur arrêté, mauvaise IP ou pare-feu | relancer uvicorn (`--host 0.0.0.0`), vérifier `PYRO_SERVER_IP`, règle pare-feu port 8000 |
| `ERR_CONNECTION_REFUSED` sur `<IP>:8000` | uvicorn lancé sans `--host 0.0.0.0`, ou arrêté | relancer ; garder **deux** terminaux (uvicorn + http.server) |
| PyroMap vide, carte sur Grenoble, console F12 : `trycloudflare … ERR_NAME_NOT_RESOLVED` | front qui lit un ancien tunnel en dur, page en cache (service worker) | adresse locale dans `index.html`/`history.html` (CU-D1), F12 → Application → Storage → *Clear site data*, ou fenêtre privée |

## 8. Points ouverts

- Wi-Fi : `X-Unit-Key` (via `/api/units/boot`), modes SONDE / BALISE et bouton à ajouter (Lyne, CU-L2 à CU-L4).
- Front : adresse du serveur en dur (trycloudflare) et carte centrée sur Grenoble (Dimitri, CU-D1).
- Côté serveur (Dimitri) : capteur en panne affiché VERT (null = 0), `X-Unit-Key` non vérifiée.
- Ordre des bits de `err` à confirmer avec la trame V2 (§5.1).
