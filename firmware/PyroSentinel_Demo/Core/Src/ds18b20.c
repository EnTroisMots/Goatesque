/**
 * ds18b20.c - température du sol (1-Wire, 1 GPIO).  SQUELETTE
 * Réf. : datasheet Maxim/Analog DS18B20 (19-7487).
 * Câblage : DQ -> GPIO open-drain + résistance de tirage 4,7 kΩ vers 3,3 V.
 *           VDD = 3,3 V (pas d'alimentation parasite). Logique 3,3 V : OK.
 * Timing 1-Wire en µs (reset 480 µs, slot 60 µs) : timer en µs, pas HAL_Delay.
 *
 * LIMITE à noter pour les seuils : puce 125 °C max ; la version étanche
 * (câble PVC + gaine) est souvent donnée pour ~100 °C. Un feu qui couve
 * peut dépasser ça -> à vérifier sur la fiche du modèle acheté.
 */
#include "ds18b20.h"
#include "config_capteurs.h"
#include "main.h"

/* ---- Partie pure ------------------------------------------------------ */
uint8_t ds18b20_crc8(const uint8_t *d, uint8_t n)   /* Maxim, poly x^8+x^5+x^4+1 */
{
    uint8_t crc = 0;
    for (uint8_t i = 0; i < n; i++) {
        uint8_t b = d[i];
        for (uint8_t k = 0; k < 8; k++) {
            uint8_t mix = (crc ^ b) & 0x01u;
            crc >>= 1;
            if (mix) crc ^= 0x8Cu;
            b >>= 1;
        }
    }
    return crc;
}

capteur_statut_t ds18b20_decoder(const uint8_t scratch[9], float *temp_c)
{
    if (ds18b20_crc8(scratch, 8) != scratch[8]) {
        return CAPTEUR_ERR_CRC;
    }
    int16_t brut = (int16_t)((scratch[1] << 8) | scratch[0]);
    float t = brut / 16.0f;                     /* 12 bits : 0,0625 °C/LSB */
    if (t < -55.0f || t > 125.0f) {
        return CAPTEUR_ERR_HORS_PLAGE;
    }
    /* 85,0 °C est aussi la valeur de mise sous tension : ne PAS la rejeter
       d'office (85 °C est plausible ici). Ne lire qu'après une conversion
       terminée suffit à éviter le piège. */
    *temp_c = t;
    return CAPTEUR_OK;
}

/* ---- Partie bus (TODO) ------------------------------------------------ */
capteur_statut_t ds18b20_init(void)
{
#if !PYRO_DS18B20_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    /* TODO : GPIO open-drain, timer 1 MHz, reset + présence. */
    return CAPTEUR_ERR_ABSENT;
#endif
}

capteur_statut_t capteur_temp_sol_lire(float *temp_c)
{
    if (temp_c == NULL) return CAPTEUR_ERR_HORS_PLAGE;
#if !PYRO_DS18B20_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    uint8_t scratch[9];
    /* TODO :
     *  1. reset ; pas d'impulsion de présence -> CAPTEUR_ERR_ABSENT
     *  2. SKIP ROM (0xCC), CONVERT T (0x44)
     *  3. attendre la fin (750 ms en 12 bits, ou scruter le bus) ;
     *     A DÉCIDER AVEC LYNE : bloquant 750 ms, ou retour CAPTEUR_ERR_PAS_PRET
     *     et 2e appel plus tard (plus économe en mode balise).
     *  4. reset, SKIP ROM, READ SCRATCHPAD (0xBE), lire 9 octets
     */
    (void)scratch;
    return CAPTEUR_ERR_ABSENT;
    /* return ds18b20_decoder(scratch, temp_c); */
#endif
}
