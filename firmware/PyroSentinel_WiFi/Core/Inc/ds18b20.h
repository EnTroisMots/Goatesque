#ifndef DS18B20_H
#define DS18B20_H
#include "capteurs.h"
uint8_t          ds18b20_crc8(const uint8_t *d, uint8_t n);
capteur_statut_t ds18b20_decoder(const uint8_t scratch[9], float *temp_c);
#endif
