/**
 * pyro_config.h - PyroSentinel : réglages de l'envoi Wi-Fi.
 * MODÈLE : copier en pyro_config.h et remplir (pyro_config.h n'est pas versionné).
 */
#ifndef PYRO_CONFIG_H
#define PYRO_CONFIG_H

/* Réseau Wi-Fi (2,4 GHz, nom sans emoji ni espace) */
#define PYRO_WIFI_SSID       "MonReseau"
#define PYRO_WIFI_PASSWORD   "mot_de_passe"

/* Serveur : adresse IP du PC qui fait tourner uvicorn, sur le MÊME réseau
   (dans PowerShell : ipconfig -> « Adresse IPv4 » de la carte Wi-Fi) */
#define PYRO_SERVER_IP       "172.20.10.2"
#define PYRO_SERVER_PORT     8000

/* Clé de l'unité (en-tête X-Unit-Key). "" = pas de clé envoyée. */
#define PYRO_UNIT_KEY        ""

/* Une trame toutes les PYRO_PERIOD_MS millisecondes */
#define PYRO_PERIOD_MS       5000U

/* Bluetooth (mise en service) : nom visible sur le téléphone et code du mode admin.
   Le code admin pourra être imprimé sur le QR code de l'unité. */
#define PYRO_BLE_NOM         "PYRO-PU-01"
#define PYRO_ADMIN_CODE      "1234"

#endif /* PYRO_CONFIG_H */
