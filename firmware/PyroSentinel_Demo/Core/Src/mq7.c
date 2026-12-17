/**
 * mq7.c - monoxyde de carbone, valeur brute ADC.  SQUELETTE
 * Réf. : datasheet Hanwei MQ-7.
 * Chauffe : 5 V pendant 60 s puis 1,4 V pendant 90 s ; la mesure valable se
 *           prend à la fin de la phase 1,4 V. Rodage initial long (48 h
 *           selon la datasheet) avant des valeurs fiables.
 * Électrique : chauffe ~150 mA sous 5 V -> convertisseur 5 V dédié,
 *           commandée par un MOSFET (jamais par un GPIO directement).
 *           Sortie du module jusqu'à 5 V -> PONT DIVISEUR obligatoire avant
 *           l'ADC (ex. 10 kΩ / 20 kΩ : 5 V -> 3,33 V, à recalculer pour garder
 *           une marge sous 3,3 V, p. ex. 12 kΩ / 22 kΩ -> 3,24 V).
 */
#include "mq7.h"
#include "config_capteurs.h"
#include "main.h"

#define MQ7_PHASE_HAUTE_MS  60000u
#define MQ7_PHASE_BASSE_MS  90000u

#if PYRO_MQ7_PRESENT
typedef enum { MQ7_ARRET, MQ7_HAUTE, MQ7_BASSE } mq7_phase_t;

static mq7_phase_t s_phase = MQ7_ARRET;
static uint32_t    s_debut_phase = 0;
static uint16_t    s_dernier_brut = 0;
static uint8_t     s_mesure_valide = 0;
#endif

capteur_statut_t mq7_init(void)
{
#if !PYRO_MQ7_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    s_phase = MQ7_HAUTE;
    s_debut_phase = HAL_GetTick();
    s_mesure_valide = 0;
    /* TODO : MOSFET chauffe en mode 5 V */
    return CAPTEUR_OK;
#endif
}

void mq7_tache(void)
{
#if PYRO_MQ7_PRESENT
    uint32_t ecoule = HAL_GetTick() - s_debut_phase;
    if (s_phase == MQ7_HAUTE && ecoule >= MQ7_PHASE_HAUTE_MS) {
        s_phase = MQ7_BASSE;                 /* TODO : chauffe -> 1,4 V (PWM) */
        s_debut_phase = HAL_GetTick();
    } else if (s_phase == MQ7_BASSE && ecoule >= MQ7_PHASE_BASSE_MS) {
        /* TODO : s_dernier_brut = moyenne ADC sur le canal MQ-7 */
        s_mesure_valide = 1;
        s_phase = MQ7_HAUTE;                 /* TODO : chauffe -> 5 V */
        s_debut_phase = HAL_GetTick();
    }
#endif
}

/* Renvoie la dernière mesure prise en fin de phase basse.
 * QUESTION OUVERTE (mode sonde) : 150 s de cycle, incompatible avec une
 * mesure "appui bouton" rapide -> à trancher avec Lyne.                 */
capteur_statut_t capteur_co_lire(uint16_t *brut_adc)
{
    if (brut_adc == NULL) return CAPTEUR_ERR_HORS_PLAGE;
#if !PYRO_MQ7_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    if (!s_mesure_valide) return CAPTEUR_ERR_PAS_PRET;
    if (s_dernier_brut == 0u || s_dernier_brut >= 16383u) {
        return CAPTEUR_ERR_HORS_PLAGE;       /* fil coupé ou saturation */
    }
    *brut_adc = s_dernier_brut;
    return CAPTEUR_OK;
#endif
}
