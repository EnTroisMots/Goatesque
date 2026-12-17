#ifndef DHT22_H
#define DHT22_H
#include "capteurs.h"
capteur_statut_t dht22_decoder(const uint8_t d[5], float *temp_c, float *humidite_pct);
capteur_statut_t dht22_lire(float *temp_c, float *humidite_pct);
#endif
