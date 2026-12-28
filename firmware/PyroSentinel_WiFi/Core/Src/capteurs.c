/**
 * capteurs.c - façade : initialisation globale et mesure complète.
 */
#include <math.h>
#include <stddef.h>
#include "capteurs.h"
#include "config_capteurs.h"

capteur_statut_t capteurs_init(void)
{
    uint8_t ok = 0;
#if PYRO_AIR_HTS221
    ok |= (hts221_init()       == CAPTEUR_OK);
#else
    ok |= (dht22_init()        == CAPTEUR_OK);
#endif
    ok |= (ds18b20_init()      == CAPTEUR_OK);
    ok |= (sol_capacitif_init()== CAPTEUR_OK);
    ok |= (anemometre_init()   == CAPTEUR_OK);
    ok |= (mq7_init()          == CAPTEUR_OK);
    return ok ? CAPTEUR_OK : CAPTEUR_ERR_ABSENT;
}

/* Remplit m ; tout capteur en erreur a son bit à 1 et une valeur NAN
 * (0 pour le CO). La trame doit se fier aux bits, pas aux valeurs.
 * Renvoie CAPTEUR_OK si au moins un capteur a répondu (choix à confirmer
 * avec Lyne), CAPTEUR_ERR_ABSENT si aucun.                              */
capteur_statut_t capteurs_lire_tout(mesure_t *m)
{
    if (m == NULL) return CAPTEUR_ERR_HORS_PLAGE;
    m->statuts = 0;

    if (capteur_temp_sol_lire(&m->temp_sol_c) != CAPTEUR_OK) {
        m->statuts |= ERR_BIT_TEMP_SOL;  m->temp_sol_c = NAN;
    }
    if (capteur_air_lire(&m->temp_air_c, &m->humidite_air_pct) != CAPTEUR_OK) {
        m->statuts |= ERR_BIT_AIR;  m->temp_air_c = NAN;  m->humidite_air_pct = NAN;
    }
    if (capteur_humidite_sol_lire(&m->humidite_sol_pct) != CAPTEUR_OK) {
        m->statuts |= ERR_BIT_HUM_SOL;  m->humidite_sol_pct = NAN;
    }
    if (capteur_vent_lire(&m->vent_kmh) != CAPTEUR_OK) {
        m->statuts |= ERR_BIT_VENT;  m->vent_kmh = NAN;
    }
    if (capteur_co_lire(&m->co_brut) != CAPTEUR_OK) {
        m->statuts |= ERR_BIT_CO;  m->co_brut = 0;
    }
    return (m->statuts == ERR_BITS_TOUS) ? CAPTEUR_ERR_ABSENT : CAPTEUR_OK;
}
