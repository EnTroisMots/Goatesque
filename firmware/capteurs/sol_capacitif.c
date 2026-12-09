/**
 * sol_capacitif.c - humidité du sol (sortie analogique -> ADC 14 bits).  SQUELETTE
 * Câblage : VCC 3,3 V (PAS 5 V : en 5 V la sortie peut dépasser 3,3 V et
 *           abîmer l'entrée ADC), AOUT -> broche ADC, GND commun.
 * Attention : certains clones "v1.2" ont un NE555 qui ne marche pas en 3,3 V
 *             (il faut la version TLC555). Vérifier le composant sur la carte.
 * Calibrage TP-03 : relever le brut à sec et dans l'eau, reporter ci-dessous.
 * Le capteur capacitif DESCEND quand l'humidité MONTE.
 */
#include "sol_capacitif.h"
#include "config_capteurs.h"
#include "main.h"

#define SOL_BRUT_SEC      12000u   /* TODO TP-03 : valeur mesurée à sec    */
#define SOL_BRUT_SATURE    6000u   /* TODO TP-03 : valeur mesurée dans l'eau */
#define SOL_MARGE          800u    /* tolérance hors calibrage avant erreur  */

/* ---- Partie pure ------------------------------------------------------ */
capteur_statut_t sol_brut_vers_pct(uint16_t brut, uint16_t brut_sec, uint16_t brut_sature,
                                   float *humidite_pct)
{
    if (brut_sec == brut_sature) return CAPTEUR_ERR_HORS_PLAGE;
    uint16_t haut = brut_sec > brut_sature ? brut_sec : brut_sature;
    uint16_t bas  = brut_sec > brut_sature ? brut_sature : brut_sec;
    if (brut > haut + SOL_MARGE || brut + SOL_MARGE < bas) {
        return CAPTEUR_ERR_HORS_PLAGE;      /* capteur débranché ou en court-circuit */
    }
    float pct = 100.0f * ((float)brut_sec - (float)brut) / ((float)brut_sec - (float)brut_sature);
    if (pct < 0.0f)   pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    *humidite_pct = pct;
    return CAPTEUR_OK;
}

capteur_statut_t sol_capacitif_init(void)
{
#if !PYRO_SOL_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    return CAPTEUR_OK;                       /* ADC initialisé par CubeMX */
#endif
}

capteur_statut_t capteur_humidite_sol_lire(float *humidite_pct)
{
    if (humidite_pct == NULL) return CAPTEUR_ERR_HORS_PLAGE;
#if !PYRO_SOL_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    uint16_t brut = 0;
    /* TODO : brut = moyenne de 8 conversions ADC sur le canal du capteur
     *        (HAL_ADC_Start / PollForConversion / GetValue / Stop).        */
    return sol_brut_vers_pct(brut, SOL_BRUT_SEC, SOL_BRUT_SATURE, humidite_pct);
#endif
}
