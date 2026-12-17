/**
 * dht22.c - température et humidité de l'air (1 fil propriétaire).  SQUELETTE
 * Réf. : datasheet Aosong AM2302/DHT22.
 * Câblage : VDD 3,3 V (plage 3,3–6 V : alimenter en 3,3 V pour que DATA
 *           reste en 3,3 V), DATA -> GPIO + tirage 4,7–10 kΩ vers 3,3 V.
 * Contraintes : >= 2 s entre deux lectures ; bits codés en durée (µs).
 */
#include "dht22.h"
#include "config_capteurs.h"
#include "main.h"

#define DHT22_INTERVALLE_MIN_MS 2000u

/* ---- Partie pure ------------------------------------------------------ */
capteur_statut_t dht22_decoder(const uint8_t d[5], float *temp_c, float *humidite_pct)
{
    if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4]) {
        return CAPTEUR_ERR_CRC;
    }
    float h = (float)((d[0] << 8) | d[1]) / 10.0f;
    float t = (float)(((d[2] & 0x7Fu) << 8) | d[3]) / 10.0f;
    if (d[2] & 0x80u) t = -t;                  /* bit de signe */
    if (h > 100.0f || t < -40.0f || t > 80.0f) {
        return CAPTEUR_ERR_HORS_PLAGE;
    }
    *temp_c = t;
    *humidite_pct = h;
    return CAPTEUR_OK;
}

/* ---- Partie bus (TODO) ------------------------------------------------ */
capteur_statut_t dht22_init(void)
{
#if !PYRO_DHT22_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    /* TODO : GPIO open-drain, timer 1 MHz. */
    return CAPTEUR_ERR_ABSENT;
#endif
}

capteur_statut_t dht22_lire(float *temp_c, float *humidite_pct)
{
    if (temp_c == NULL || humidite_pct == NULL) return CAPTEUR_ERR_HORS_PLAGE;
#if !PYRO_DHT22_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    static uint32_t derniere = 0;
    static uint8_t  deja_lu = 0;
    if (deja_lu && (HAL_GetTick() - derniere) < DHT22_INTERVALLE_MIN_MS) {
        return CAPTEUR_ERR_PAS_PRET;
    }
    uint8_t d[5] = {0};
    /* TODO :
     *  1. DATA à 0 pendant >= 1 ms, puis relâcher
     *  2. réponse capteur 80 µs bas / 80 µs haut, sinon CAPTEUR_ERR_ABSENT
     *  3. 40 bits : haut ~26 µs = 0, ~70 µs = 1 ; dépassement -> CAPTEUR_ERR_TIMEOUT
     */
    derniere = HAL_GetTick();
    deja_lu = 1;
    (void)d;
    return CAPTEUR_ERR_ABSENT;
    /* return dht22_decoder(d, temp_c, humidite_pct); */
#endif
}

#if !PYRO_AIR_HTS221
capteur_statut_t capteur_air_lire(float *temp_c, float *humidite_pct)
{
    return dht22_lire(temp_c, humidite_pct);
}
#endif
