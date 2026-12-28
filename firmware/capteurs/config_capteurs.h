/**
 * config_capteurs.h - PyroSentinel (partie Riadil)
 * Réglages de compilation de la couche capteurs. N'ajoute AUCUNE signature
 * à capteurs.h : uniquement des constantes et des helpers internes.
 */
#ifndef CONFIG_CAPTEURS_H
#define CONFIG_CAPTEURS_H

#include <stdint.h>
#include "capteurs.h"

/* ---- Source de la mesure d'air -------------------------------------------
 * 1 : capteur_air_lire() lit le HTS221 soudé sur la B-U585I-IOT02A (démo).
 * 0 : capteur_air_lire() lit le DHT22 (capteur cible du projet).
 * Même signature dans les deux cas : Lyne n'a rien à changer.            */
#ifndef PYRO_AIR_HTS221
#define PYRO_AIR_HTS221        1
#endif

/* Bus I2C interne de la carte (HTS221 en 0x5F, PH4 = SCL, PH5 = SDA).    */
#define PYRO_HTS221_HI2C       hi2c2

/* ---- Capteurs réellement câblés -------------------------------------------
 * 0 = pas encore monté : la fonction renvoie CAPTEUR_ERR_ABSENT,
 * le bit err correspondant passe à 1 et le champ part à null.            */
#ifndef PYRO_DS18B20_PRESENT
#define PYRO_DS18B20_PRESENT   0
#endif
#ifndef PYRO_DHT22_PRESENT
#define PYRO_DHT22_PRESENT     0
#endif
#ifndef PYRO_SOL_PRESENT
#define PYRO_SOL_PRESENT       0
#endif
#ifndef PYRO_VENT_PRESENT
#define PYRO_VENT_PRESENT      0
#endif
#ifndef PYRO_MQ7_PRESENT
#define PYRO_MQ7_PRESENT       0
#endif

/* ---- Bits du champ statuts / err (ordre de capteurs.h) --------------------
 * À VÉRIFIER contre la trame V2 §5.1 (Lyne). Si l'ordre diffère, on ne
 * change que ces 5 lignes.                                                */
#define ERR_BIT_TEMP_SOL   (1u << 0)   /* DS18B20                 */
#define ERR_BIT_AIR        (1u << 1)   /* DHT22 (ou HTS221 démo)  */
#define ERR_BIT_HUM_SOL    (1u << 2)   /* capacitif               */
#define ERR_BIT_VENT       (1u << 3)   /* anémomètre              */
#define ERR_BIT_CO         (1u << 4)   /* MQ-7                    */
#define ERR_BITS_TOUS      (0x1Fu)

/* ---- Initialisations par capteur (appelées par capteurs_init) ---------- */
capteur_statut_t hts221_init(void);
capteur_statut_t ds18b20_init(void);
capteur_statut_t dht22_init(void);
capteur_statut_t sol_capacitif_init(void);
capteur_statut_t anemometre_init(void);
capteur_statut_t mq7_init(void);

#endif /* CONFIG_CAPTEURS_H */
