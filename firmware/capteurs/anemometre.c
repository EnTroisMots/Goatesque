/**
 * anemometre.c - vitesse du vent.  SQUELETTE (modèle pas encore commandé)
 * Hypothèse : anémomètre à coupelles à contact (ILS), une impulsion par tour,
 * type "weather meter" SparkFun/Argent : 2,4 km/h par Hz (fiche fabricant).
 * A REPRENDRE dès que le modèle est choisi (facteur et câblage).
 * Câblage ILS : un fil au GPIO (pull-up interne 3,3 V), l'autre à GND.
 * Un modèle à sortie 0–5 V ou 4–20 mA demanderait un pont diviseur / une
 * résistance de mesure : NE PAS brancher directement sur la carte.
 *
 * Note pour Lyne : sur STM32U5 le callback est HAL_GPIO_EXTI_Rising_Callback().
 * Je ne le définis PAS ici (elle l'utilise sûrement pour le bouton) :
 * il suffit d'y appeler anemometre_impulsion_isr() pour la bonne broche.
 */
#include "anemometre.h"
#include "config_capteurs.h"
#include "main.h"

#define VENT_KMH_PAR_HZ      2.4f
#define VENT_ANTIREBOND_MS   5u        /* 150 km/h ≈ 62 Hz ≈ 16 ms/tour */
#define VENT_FENETRE_MIN_MS  1000u
#define VENT_MAX_KMH         250.0f

static volatile uint32_t s_impulsions = 0;
static volatile uint32_t s_derniere_ms = 0;
#if PYRO_VENT_PRESENT
static uint32_t          s_debut_fenetre = 0;
#endif

/* ---- Partie pure ------------------------------------------------------ */
capteur_statut_t vent_impulsions_vers_kmh(uint32_t impulsions, uint32_t duree_ms,
                                          float kmh_par_hz, float *vitesse_kmh)
{
    if (duree_ms == 0u) return CAPTEUR_ERR_PAS_PRET;
    float v = kmh_par_hz * (float)impulsions * 1000.0f / (float)duree_ms;
    if (v > VENT_MAX_KMH) return CAPTEUR_ERR_HORS_PLAGE;
    *vitesse_kmh = v;
    return CAPTEUR_OK;
}

void anemometre_impulsion_isr(void)
{
    uint32_t now = HAL_GetTick();
    if (now - s_derniere_ms >= VENT_ANTIREBOND_MS) {
        s_impulsions++;
        s_derniere_ms = now;
    }
}

capteur_statut_t anemometre_init(void)
{
#if !PYRO_VENT_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    s_impulsions = 0;
    s_debut_fenetre = HAL_GetTick();
    return CAPTEUR_OK;
#endif
}

/* Vent moyen depuis le dernier appel (fenêtre >= 1 s). Un vent nul donne
 * 0,0 km/h avec CAPTEUR_OK : c'est une vraie mesure, pas une absence.
 * LIMITE : un ILS débranché donne aussi 0 -> indétectable par ce modèle.  */
capteur_statut_t capteur_vent_lire(float *vitesse_kmh)
{
    if (vitesse_kmh == NULL) return CAPTEUR_ERR_HORS_PLAGE;
#if !PYRO_VENT_PRESENT
    return CAPTEUR_ERR_ABSENT;
#else
    uint32_t now = HAL_GetTick();
    uint32_t duree = now - s_debut_fenetre;
    if (duree < VENT_FENETRE_MIN_MS) return CAPTEUR_ERR_PAS_PRET;
    __disable_irq();
    uint32_t n = s_impulsions;
    s_impulsions = 0;
    __enable_irq();
    s_debut_fenetre = now;
    return vent_impulsions_vers_kmh(n, duree, VENT_KMH_PAR_HZ, vitesse_kmh);
#endif
}
