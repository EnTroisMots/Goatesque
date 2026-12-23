# Firmware capteurs PyroSentinel (partie Riadil)

> Résumé complet, étape par étape : [RECAP_RIADIL.md](RECAP_RIADIL.md) · Mode d'emploi et dépannage : [GUIDE_FONCTIONNEMENT.md](GUIDE_FONCTIONNEMENT.md)

Branche `riadil/capteurs`. Lecture des capteurs + trame JSON + outils de test,
alignés sur la trame v1 du serveur (`main.py` v1.2.1 de ce dépôt).

```
firmware/
├── capteurs/            code de référence (ce que Lyne intègre)
│   ├── capteurs.h       contrat d'interface, INCHANGÉ (v0.1)
│   ├── config_capteurs.h  réglages : capteurs présents, HTS221 ou DHT22, bits de err
│   ├── hts221.c/.h      capteur temp./humidité de la carte (démo), testé sur carte
│   ├── ds18b20, dht22, sol_capacitif, anemometre, mq7 (.c/.h)  squelettes
│   └── capteurs.c       capteurs_init() et capteurs_lire_tout()
├── demo/
│   ├── trame_demo.c/.h  mesure_t -> ligne JSON (null si absent, err)
│   └── main_extrait.c   ce qu'il faut mettre dans les zones USER CODE de main.c
├── tests/               25 tests sur PC (décodage, CRC, arrondis, null)
├── PyroSentinel_Demo/   projet STM32CubeIDE prêt à flasher (B-U585I-IOT02A)
├── PyroSentinel_WiFi/   projet CubeIDE : shield X-NUCLEO-67W61M1, mise en service BLE (Appli/App/pyro_ble.c) et envoi des trames en Wi-Fi (pyro_wifi.c)
├── ST67_Pont/           projet CubeIDE : pont UART pour mettre à jour le module Wi-Fi
├── RECAP_RIADIL.md      récapitulatif étape par étape (capteurs + Wi-Fi)
├── GUIDE_FONCTIONNEMENT.md  mode d'emploi et dépannage
└── PROTOCOLE_TESTS_WIFI.md  protocole de démonstration Wi-Fi (T1 à T10)
outils/
├── passerelle_usb.py    carte en USB -> POST /api/measures (plan B si pas de Wi-Fi)
├── essais_trames.py     4 trames de test + fiche de résultats
├── resultats_trames_20261209_1000.md
├── essais_serveur.py    46 essais de l'API du serveur v1.3.0
└── resultats_serveur_20261216_1143.md
```

`PyroSentinel_WiFi` : copier `Appli/App/pyro_config_exemple.h` en `pyro_config.h` (réseau, mot de passe, IP du serveur) avant le build. Ce fichier n'est jamais versionné.

`PyroSentinel_Demo/Core` et `PyroSentinel_WiFi/Core` contiennent une **copie** des fichiers de `capteurs/` et `demo/`.
La référence est `capteurs/` : en cas de modification, recopier dans `Core/`.

## Ouvrir le projet CubeIDE

Les pilotes HAL (`Drivers/`) et le build (`Debug/`) ne sont pas versionnés.
1. CubeIDE : *File → Import → Existing Projects into Workspace* → `firmware/PyroSentinel_Demo`
2. Ouvrir `PyroSentinel_Demo.ioc` → *Generate Code* (recrée `Drivers/`, ne touche pas aux zones USER CODE)
3. Build, Run. Port COM du ST-LINK à 115200 : une trame toutes les 5 s.

Configuration : I2C2 (PH4/PH5) pour le HTS221, USART1 (PA9/PA10) pour le port COM, RNG pour le `seq` de départ.
Pas de FreeRTOS, pas de TrustZone. Le shield X-NUCLEO-67W61M1 peut rester branché (pas utilisé ici).

## Résultat du 09/12/2026

Carte → USB → passerelle → serveur → PyroMap : 20 trames en 201, aucun doublon,
`t_sol`/`h_sol`/`co_raw`/`vent_moy` stockés à null, `err = 29`.
`t_air` ≈ 34,6 °C en salle : le HTS221 est chauffé par la carte (+10 °C environ),
d'où le DHT22 déporté pour le produit.

## Tests sur PC

```bash
cd firmware/tests
gcc -std=c11 -Wall -Wextra -Istub -I../capteurs -I../demo test_hote.c ../capteurs/*.c ../demo/trame_demo.c -lm -o test_hote && ./test_hote
```

## Outils

```bash
pip install pyserial requests
python outils/passerelle_usb.py --lister
python outils/passerelle_usb.py --port COM3 [--url http://<serveur>/api/measures] [--cle <X-Unit-Key>]
python outils/essais_trames.py [--url http://<serveur>]
```

## Points ouverts

**Lyne**
- Ordre des bits de `err` : celui de `capteurs.h` (0 DS18B20, 1 air, 2 humidité sol, 3 vent, 4 MQ-7), à aligner sur la trame V2 §5.1 (`config_capteurs.h`).
- Capteur pas encore monté : bit `err` à 1 (choix actuel) ou seulement `null` ?
- `capteurs_lire_tout()` renvoie OK si au moins un capteur répond (détail dans `statuts`).
- DS18B20 : lecture bloquante 750 ms ou `CAPTEUR_ERR_PAS_PRET` + 2e appel ?
- MQ-7 en mode sonde : cycle de chauffe de 150 s.
- Anémomètre : appeler `anemometre_impulsion_isr()` depuis `HAL_GPIO_EXTI_Rising_Callback()`.
- Wi-Fi : shield X-NUCLEO-67W61M1 ou EMW3080 intégré ? (broches Arduino D3, D5, D6, D10–D13 réservées par le shield)

**Dimitri** (constats des essais, voir `outils/resultats_trames_*.md`)
- `evaluer_criticite()` remplace `null` par 0 : une sonde en panne s'affiche VERT.
- `X-Unit-Key` non vérifiée.
- Doublon `(unit_id, seq)` : après un reset avec `seq = 0`, les trames sont jetées (parade : `seq` de départ aléatoire).
- Doublon répondu en 201 (un 409 serait plus clair).
- `simulateur.py` utilise d'anciens noms de champs.
