/* pyro_ble.h - PyroSentinel : mise en service de l'unité par Bluetooth (BLE) */
#ifndef PYRO_BLE_H
#define PYRO_BLE_H

#include <stddef.h>
#include <stdint.h>
#include "w6x_types.h"

/* À appeler une fois le pilote ST67 initialisé (main_app_3).
   buf : tampon où le pilote copie les données reçues en BLE. */
void pyro_ble_start(uint8_t *buf, size_t taille);

/* À appeler au début de APP_ble_cb (main_app.c) : transmet les événements BLE. */
void pyro_ble_evenement(W6X_event_id_t id, void *args);

#endif /* PYRO_BLE_H */
