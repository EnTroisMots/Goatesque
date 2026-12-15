# PyroSentinel : récapitulatif du travail de Riadil (9 au 15/12/2026)

Partie électronique et capteurs. Carte : **B-U585I-IOT02A** (STM32U585) + shield **X-NUCLEO-67W61M1** (module Wi-Fi ST67W611M1).

## Résultat en bref

| Quoi | État |
|---|---|
| Lecture du capteur HTS221 de la carte + trame JSON | ✅ testé sur carte |
| Squelettes des 5 capteurs (DS18B20, DHT22, sol, anémomètre, MQ-7) | ✅ décodage testé sur PC |
| Passerelle USB → serveur de Dimitri (plan B) | ✅ 20 trames reçues, 0 erreur |
| 4 trames de test contre le serveur | ✅ fiche de résultats |
| Shield Wi-Fi porté sur notre carte | ✅ |
| Module Wi-Fi mis à jour (ancien lot) en **2.0.106** | ✅ |
| Scan Wi-Fi, connexion, adresse IP, ping Internet | ✅ |
| Envoi des trames par Wi-Fi (HTTP POST) | ⏳ à faire |

---

## Partie 1 : capteurs et démo USB (9/12)

1. **HTS221** (`firmware/capteurs/hts221.c`) : lecture en I2C2 (PH4/PH5), mode « une mesure à la demande », calibrage d'usine. `capteur_air_lire()` lit le HTS221 en démo et le DHT22 plus tard (réglage `PYRO_AIR_HTS221`) : **capteurs.h inchangé**.
2. **Trame JSON** (`firmware/demo/trame_demo.c`) : champs du serveur (`unit_id`, `seq`, `t_air`…), °C à 1 décimale, % entier, `null` si capteur absent, `err` = un bit par capteur en panne.
3. **Squelettes** des 5 capteurs : CRC, conversions et contrôles de plage écrits et testés (25 tests sur PC) ; partie bus en `TODO`.
4. **Projet CubeIDE** `PyroSentinel_Demo` : une trame toutes les 5 s sur USART1 (port COM du ST-LINK, 115200).
5. **Passerelle** `outils/passerelle_usb.py` : lit l'USB, envoie au serveur (`POST /api/measures`), garde les trames si le serveur tombe.
6. **Essais** `outils/essais_trames.py` : correcte → 201, champ manquant → 422, doublon → ignoré, `err = 6` + null → 201.

Constat : le HTS221 lit ~34 °C en salle (chauffé par la carte) → argument pour le DHT22 déporté.

---

## Partie 2 : shield Wi-Fi X-NUCLEO-67W61M1 (10 au 15/12)

### Étape 1 : porter l'exemple de ST sur notre carte

ST ne fournit le pilote (pack **X-CUBE-ST67W61 1.3.0**) que pour la NUCLEO-U575ZI-Q. Même processeur, broches différentes → nouveau projet CubeMX `PyroSentinel_WiFi` :

| Signal | Arduino | Broche B-U585 | Réglage |
|---|---|---|---|
| SPI SCK / MISO / MOSI | D13 / D12 / D11 | PE13 / PE14 / PE15 | SPI1 maître, 8 bits, CPOL 0 / CPHA 0 |
| SPI_CS | D10 | PE12 | sortie |
| SPI_RDY | D3 | PB2 | EXTI2, fronts montant **et** descendant |
| CHIP_EN | D5 | PE0 | sortie, niveau bas au départ |
| BOOT | D6 | PB6 | sortie, **niveau bas** (mode normal) |
| Console | — | PA9 / PA10 | USART1, 921600 bauds |

Autres réglages : GPDMA1 (canal 0 = SPI1_TX, canal 1 = SPI1_RX), priorités d'interruption 5 (7 pour l'UART), base de temps TIM1, horloge 160 MHz, FreeRTOS (heap 200 000), application **CLI**, architecture **T01**.

Pièges rencontrés :
- CubeMX n'appelait pas `MX_SPI1_Init()` (case « Do Not Generate Function Call ») → décochée.
- Callback UART à activer (`Register Callback → UART = ENABLE`).
- Étiquette `USER_BUTTON` attendue en majuscules par le code de ST (PC13).
- Ajouter la section `FSymTab` dans `STM32U585AIIXQ_FLASH.ld` (table des commandes de la console).

### Étape 2 : diagnostic du blocage

- La carte démarre, puis se fige après « Host info ».
- Débogueur → **HardFault** dans `spi_header_validate()` : l'en-tête SPI reçu du module vaut **0x5501** au lieu de **0x55AA**.
- Identique à 40 MHz et à 10 MHz → pas un problème électrique : le module parle un format que le pilote 1.3.0 ne connaît pas.
- Lecture de la puce : module fabriqué **2024, semaine 47** (ancien lot) → **logiciel interne trop ancien**.

### Étape 3 : mettre à jour le module sans Nucleo

Les scripts de ST exigent une NUCLEO-U575ZI-Q. On a fait un petit programme **`ST67_Pont`** qui transforme notre carte en pont :

```
PC (outils ST) ── USB/COM3 ── B-U585 (ST67_Pont) ── UART D0/D1 (PD9/PD8) ── module
```

- USART1 (PC) et USART3 (module) à **2 000 000 bauds**, recopie des octets dans les deux sens.
- BOOT = 1 puis redémarrage par CHIP_EN → module en mode mise à jour.
- Redémarrage automatique du module après 250 ms de silence, tant que la poignée de main (« OK ») n'a pas réussi.

Correction côté outils (sinon la poignée de main échoue) : `speed_uart_boot = 2000000` au lieu de 500000 dans
- `NCP_info\chips\qcc743\eflash_loader\eflash_loader_cfg.ini`
- `QConn_Flash\chips\qcc743\eflash_loader\eflash_loader_cfg.conf`

(dossier `STM32Cube\Repository\Packs\STMicroelectronics\X-CUBE-ST67W61\1.3.0\Projects\ST67W6X_Scripts\Binaries`).

Commandes (PowerShell, dans `Binaries`, carte flashée avec `ST67_Pont`, appui sur RESET avant chaque commande) :

```powershell
# Lecture (sans risque)
.\NCP_info\QConn_Eflash.exe -r --efuse --chipname=qcc743 -p COM3 --start=0x0 --end=0x1ff --file=$env:TEMP\ncp_info.bin
.\NCP_info\read_chip_info.exe $env:TEMP\ncp_info.bin

# Mise à jour vers 2.0.106
(Get-Content NCP_Binaries\mission_t01_flash_prog_cfg.ini) -replace 'st67w611m_mission_t01_vxxx.bin','st67w611m_mission_t01_v2.0.106.bin' | Set-Content -Encoding Ascii NCP_Binaries\mission_t01_flash_prog_cfg_auto.ini
.\QConn_Flash\QConn_Flash_Cmd.exe --port COM3 --config "$PWD\NCP_Binaries\mission_t01_flash_prog_cfg_auto.ini" --efuse="$PWD\NCP_Binaries\efusedata.bin"
```

Résultat : `Verify success`, `[All Success]` en 17 s. Le module est verrouillé par ST et a un anti-retour : impossible de revenir à une version plus ancienne (ce n'est pas un problème).

### Étape 4 : validation

Reflash de `PyroSentinel_WiFi` (BOOT = 0), console Tera Term 921600 :

- `info` → **SDK Version 2.0.106**, Wi-Fi / Net / MQTT init done.
- `wifi_scan` → ~20 réseaux détectés.
- `wifi_sta_connect <SSID> <mot de passe>` → connecté, IP **172.20.10.10**.
- `ping 8.8.8.8` → 4/4 réponses, 0 % de perte.

Conditions pour le partage de connexion iPhone :
- nom **sans emoji ni espace** (Réglages → Général → Informations → Nom) ;
- **« Optimiser la compatibilité »** activé (2,4 GHz, seule bande du module) ;
- écran Partage de connexion **ouvert** pendant la connexion.

---

## Pour reprendre (équipe)

- **Ouvrir un projet** : CubeIDE → Import → Existing Projects → `firmware/<projet>` → ouvrir le `.ioc` → *Generate Code* (recrée `Drivers/` et `Middlewares/`, non versionnés). Il faut les packs X-CUBE-ST67W61 1.3.0 et X-CUBE-FREERTOS installés.
- **Le module de ce shield est déjà à jour** : pas besoin de refaire l'étape 3. Un autre shield d'un ancien lot donnera le même symptôme (en-tête 0x5501) → procédure de l'étape 3.
- **SPI** : réglé à 10 MHz pour le diagnostic ; 40 MHz (valeur ST) peut être réessayé.
- **Tera Term** : Réception LF, Émission CR, écho local désactivé.

## Reste à faire

1. Connexion Wi-Fi automatique au démarrage (SSID/mot de passe en configuration, pas en dur dans le dépôt).
2. Envoi de la trame JSON en `POST /api/measures` via le client HTTP du pilote ST.
3. Serveur joignable depuis le Wi-Fi : PC sur le même réseau (port 8000 ouvert dans le pare-feu) ou serveur en ligne.
4. Signalés à Dimitri : `null` traité comme 0 (capteur en panne affiché VERT), `X-Unit-Key` non vérifiée, doublons après redémarrage.
