# PyroSentinel : protocole de test de la chaîne Wi-Fi

> Fiche d'essai, partie Riadil (électronique et capteurs). À remplir pendant la démonstration.
> Date : ____/____/2026 · Testeur : ______________ · Observateur : ______________

## 1. Objectif

Montrer que la balise envoie seule ses mesures au serveur par Wi-Fi, qu'elles sont stockées et affichées en temps réel, et que la chaîne se rétablit seule après une coupure.

```
HTS221 → STM32U585 → SPI → module ST67 (2.0.106) → Wi-Fi → iPhone « Malcom » → PC (serveur 1.3.0) → base → PyroMap
```

## 2. Montage

| Élément | Réglage |
|---|---|
| Carte | B-U585I-IOT02A + shield X-NUCLEO-67W61M1, firmware **PyroSentinel_WiFi** |
| Capteur | HTS221 de la carte (I2C2) ; autres capteurs absents (`err = 29`) |
| Réseau | Partage de connexion iPhone « Malcom », 2,4 GHz (« Optimiser la compatibilité ») |
| Serveur | PC `172.20.10.4`, `uvicorn main:app --host 0.0.0.0 --port 8000` (version 1.3.0), port 8000 ouvert dans le pare-feu |
| Supervision | PyroMap `http://localhost:5500/index.html` |
| Console | Tera Term, COM3, 921600 bauds, réception LF, émission CR, écho local désactivé |
| Trames | toutes les 5 s, `POST /api/measures`, unité `PU-01` |

## 3. Vérifications avant de commencer

- [ ] Partage de connexion actif, écran iPhone ouvert
- [ ] PC connecté à « Malcom » (`ipconfig` → `172.20.10.4`)
- [ ] `http://172.20.10.4:8000/api/health` → `"version": "1.3.0"`
- [ ] PyroMap ouvert, badge **« Connecté (Temps Réel) »** vert
- [ ] Tera Term ouvert sur COM3 à 921600

## 4. Tests de fonctionnement

| # | Test | Procédure | Attendu | Mesuré / observé | OK ? |
|---|---|---|---|---|---|
| T1 | Démarrage autonome | Appuyer sur RESET | Tera Term : `connexion au Wi-Fi "Malcom"` → `IP 172.20.10.10` → `Wi-Fi OK` en moins de 20 s | | ☐ |
| T2 | Envoi périodique | Observer 15 s | `seq=… -> HTTP 201 success VERT` toutes les 5 s ; serveur : `172.20.10.10 … POST /api/measures 201` ; LED verte | | ☐ |
| T3 | Mesure réelle | Souffler 5 s sur la carte, puis ouvrir `http://172.20.10.4:8000/api/measures/latest` | `t_air` et `h_air` augmentent | t_air avant : ____ °C / après : ____ °C | ☐ |
| T4 | Temps réel | Observer PyroMap (zone Toulon) | Point `PU-01` mis à jour sans recharger la page | | ☐ |
| T5 | Historique | Bouton **Historique** de PyroMap | Dernières mesures de `PU-01` listées | | ☐ |

## 5. Tests de robustesse

| # | Test | Procédure | Attendu | Mesuré / observé | OK ? |
|---|---|---|---|---|---|
| T6 | Coupure Wi-Fi | Couper le partage iPhone 20 s, puis le rallumer | LED rouge et tentatives de connexion, puis reconnexion **automatique** et retour à `201` | Temps de reprise : ____ s | ☐ |
| T7 | Serveur arrêté | `Ctrl+C` sur le serveur 15 s, puis le relancer | `echec reseau (-2)` + LED rouge, puis retour à `201` | Temps de reprise : ____ s | ☐ |
| T8 | Redémarrage de la carte | RESET en cours d'envoi | Trames en `success`, jamais en `duplicate_ignored` | | ☐ |

## 6. Tests du serveur

| # | Test | Procédure | Attendu | Mesuré / observé | OK ? |
|---|---|---|---|---|---|
| T9 | Validation des trames | `…\.venv\Scripts\python.exe …\outils_riadil\essais_serveur.py` | Bilan 45/46 ; refus 422 (trame invalide) et 401 (mauvaise clé) | Bilan : ____ / 46 | ☐ |
| T10 | Alerte rouge | Envoyer la trame de feu ci-dessous (unité `PU-DEMO`) | Réponse `success` + `ROUGE` ; alerte affichée dans PyroMap | | ☐ |

Commande T10 (PowerShell) :

```powershell
$t = '{"unit_id":"PU-DEMO","seq":' + (Get-Random -Maximum 99999999) + ',"mode":"BALISE","lat":43.121,"lon":5.94,"t_sol":75.0,"t_air":30.0,"h_air":40,"err":0}'
Invoke-RestMethod -Uri http://172.20.10.4:8000/api/measures -Method Post -ContentType "application/json" -Body $t
```

## 7. Écarts et limites connus

| Écart | Cause | Suite |
|---|---|---|
| `t_air` ≈ 10 °C au-dessus de l'ambiant | HTS221 chauffé par la carte | DHT22 déporté (capteur cible) |
| `t_sol`, `h_sol`, `co_raw`, vent à `null`, `err = 29` | capteurs pas encore câblés | câblage et pilotes (tâches 4 et 6) |
| Sonde en panne classée VERT (1 écart sur 46 en T9) | serveur : `null` traité comme 0 | demandé à Dimitri : état « inconnu » |
| Adresse d'un tunnel Cloudflare écrite en dur dans PyroMap | réglage de test de Dimitri | remplacée par l'adresse locale pour la démo ; à corriger dans le dépôt |

## 8. Plan B (si le Wi-Fi échoue)

Flasher **PyroSentinel_Demo**, puis `…\.venv\Scripts\python.exe outils_riadil\passerelle_usb.py --port COM3`. Même trame, même serveur, transmise par USB.

## 9. Conclusion

- Tests réussis : ____ / 10
- Remarques du professeur :

&nbsp;

- Conclusion : ☐ chaîne Wi-Fi validée  ☐ validée avec réserves  ☐ non validée
