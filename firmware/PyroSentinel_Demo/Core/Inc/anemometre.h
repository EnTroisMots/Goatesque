#ifndef ANEMOMETRE_H
#define ANEMOMETRE_H
#include "capteurs.h"
capteur_statut_t vent_impulsions_vers_kmh(uint32_t impulsions, uint32_t duree_ms,
                                          float kmh_par_hz, float *vitesse_kmh);
void anemometre_impulsion_isr(void);
#endif
