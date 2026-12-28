#ifndef SOL_CAPACITIF_H
#define SOL_CAPACITIF_H
#include "capteurs.h"
capteur_statut_t sol_brut_vers_pct(uint16_t brut, uint16_t brut_sec, uint16_t brut_sature,
                                   float *humidite_pct);
#endif
