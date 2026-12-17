/**
 * capteurs.h - PyroSentinel
 * Contrat d'interface entre la lecture des capteurs (Riadil)
 * et le firmware principal (Lyne).
 *
 * Carte : B-U585I-IOT02A (STM32U585)
 * Version : 0.1 (proposition, à valider avec Lyne)
 *
 * Règles :
 *  - Chaque fonction renvoie un statut et écrit la valeur dans son unité.
 *  - Ne jamais renvoyer une valeur inventée en cas d'erreur.
 *  - Toute modification de signature doit être validée par Lyne
 *    et notée dans le journal des décisions.
 */
#ifndef CAPTEURS_H
#define CAPTEURS_H

#include <stdint.h>

typedef enum {
    CAPTEUR_OK = 0,
    CAPTEUR_ERR_ABSENT,      /* pas de réponse (1-Wire sans présence, DHT muet...) */
    CAPTEUR_ERR_CRC,         /* somme de contrôle fausse */
    CAPTEUR_ERR_TIMEOUT,     /* délai dépassé */
    CAPTEUR_ERR_HORS_PLAGE,  /* valeur physiquement impossible */
    CAPTEUR_ERR_PAS_PRET     /* ex. MQ-7 pas encore chauffé, DHT22 lu trop tôt */
} capteur_statut_t;

/* Initialisation de tous les capteurs (GPIO, ADC, timers). Appel unique au démarrage. */
capteur_statut_t capteurs_init(void);

/* DS18B20 - température du sol, en °C */
capteur_statut_t capteur_temp_sol_lire(float *temp_c);

/* DHT22 - température de l'air en °C et humidité relative en % */
capteur_statut_t capteur_air_lire(float *temp_c, float *humidite_pct);

/* Capteur capacitif - humidité du sol, en % (0 = sec, 100 = saturé, après calibrage) */
capteur_statut_t capteur_humidite_sol_lire(float *humidite_pct);

/* Anémomètre - vitesse du vent, en km/h */
capteur_statut_t capteur_vent_lire(float *vitesse_kmh);

/* MQ-7 - monoxyde de carbone, valeur brute ADC (0..16383 en 14 bits) */
capteur_statut_t capteur_co_lire(uint16_t *brut_adc);

/* Mesure complète, pratique pour la machine à états */
typedef struct {
    float    temp_sol_c;
    float    temp_air_c;
    float    humidite_air_pct;
    float    humidite_sol_pct;
    float    vent_kmh;
    uint16_t co_brut;
    uint8_t  statuts;   /* bit i = 1 si le capteur i est en erreur (ordre ci-dessus) */
} mesure_t;

capteur_statut_t capteurs_lire_tout(mesure_t *m);

#endif /* CAPTEURS_H */
