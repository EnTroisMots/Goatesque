/* hts221.h - capteur temp./humidité soudé sur la B-U585I-IOT02A (démo) */
#ifndef HTS221_H
#define HTS221_H
#include "capteurs.h"

capteur_statut_t hts221_init(void);
capteur_statut_t hts221_lire(float *temp_c, float *humidite_pct);

/* Conversion pure (testable sur PC) : brut 16 bits -> unités physiques. */
typedef struct {
    float   h0_rh, h1_rh;        /* %HR  */
    float   t0_degc, t1_degc;    /* °C   */
    int16_t h0_t0_out, h1_t0_out;
    int16_t t0_out, t1_out;
} hts221_calib_t;

capteur_statut_t hts221_calib_decoder(const uint8_t c[16], hts221_calib_t *cal);
capteur_statut_t hts221_convertir(const hts221_calib_t *cal, int16_t h_out, int16_t t_out,
                                  float *temp_c, float *humidite_pct);
#endif
