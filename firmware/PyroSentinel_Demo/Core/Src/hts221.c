/**
 * hts221.c - lecture du HTS221 de la B-U585I-IOT02A (I2C2, adresse 0x5F).
 * Réf. : datasheet ST HTS221 (DocID026181) §7 (registres) et TN1218
 * (interprétation des sorties humidité / température).
 *
 * Mode one-shot : le capteur dort entre deux mesures (bon pour la conso).
 * Niveau électrique : composant interne alimenté en 3,3 V par la carte,
 * aucun câblage externe, aucun risque de tension.
 *
 * LIMITE : le HTS221 est sur le PCB, à côté du MCU et du module Wi-Fi.
 * Il mesure la température "de la carte", souvent 1 à 3 °C au-dessus de
 * l'air ambiant. Suffisant pour une démo de chaîne, pas pour des seuils.
 */
#include "hts221.h"
#include "config_capteurs.h"
#include "main.h"

#define HTS221_ADDR      (0x5Fu << 1)
#define REG_WHO_AM_I     0x0Fu
#define WHO_AM_I_VAL     0xBCu
#define REG_CTRL1        0x20u   /* PD | BDU | ODR                       */
#define REG_CTRL2        0x21u   /* bit0 ONE_SHOT                        */
#define REG_STATUS       0x27u   /* bit0 T_DA, bit1 H_DA                 */
#define REG_HUM_OUT_L    0x28u   /* 0x28..0x2B : H_OUT puis T_OUT        */
#define REG_CALIB        0x30u   /* 0x30..0x3F                           */
#define AUTO_INC         0x80u   /* bit 7 de la sous-adresse             */
#define I2C_TIMEOUT_MS   20u
#define CONV_TIMEOUT_MS  200u

extern I2C_HandleTypeDef PYRO_HTS221_HI2C;

static hts221_calib_t s_cal;
static uint8_t        s_pret = 0;

/* ------------------------------------------------------------------ */
/* Partie pure (sans HAL)                                             */
/* ------------------------------------------------------------------ */
capteur_statut_t hts221_calib_decoder(const uint8_t c[16], hts221_calib_t *cal)
{
    uint16_t t0_x8 = (uint16_t)(((c[5] & 0x03u) << 8) | c[2]);
    uint16_t t1_x8 = (uint16_t)(((c[5] & 0x0Cu) << 6) | c[3]);

    cal->h0_rh     = c[0] / 2.0f;
    cal->h1_rh     = c[1] / 2.0f;
    cal->t0_degc   = t0_x8 / 8.0f;
    cal->t1_degc   = t1_x8 / 8.0f;
    cal->h0_t0_out = (int16_t)((c[7]  << 8) | c[6]);
    cal->h1_t0_out = (int16_t)((c[11] << 8) | c[10]);
    cal->t0_out    = (int16_t)((c[13] << 8) | c[12]);
    cal->t1_out    = (int16_t)((c[15] << 8) | c[14]);

    /* Calibrage illisible -> division par zéro : on refuse. */
    if (cal->h1_t0_out == cal->h0_t0_out || cal->t1_out == cal->t0_out) {
        return CAPTEUR_ERR_CRC;
    }
    return CAPTEUR_OK;
}

capteur_statut_t hts221_convertir(const hts221_calib_t *cal, int16_t h_out, int16_t t_out,
                                  float *temp_c, float *humidite_pct)
{
    float t = cal->t0_degc + (float)(t_out - cal->t0_out) * (cal->t1_degc - cal->t0_degc)
                             / (float)(cal->t1_out - cal->t0_out);
    float h = cal->h0_rh + (float)(h_out - cal->h0_t0_out) * (cal->h1_rh - cal->h0_rh)
                           / (float)(cal->h1_t0_out - cal->h0_t0_out);

    if (t < -40.0f || t > 120.0f) {          /* plage datasheet */
        return CAPTEUR_ERR_HORS_PLAGE;
    }
    if (h < 0.0f)   h = 0.0f;                /* saturation recommandée par TN1218 */
    if (h > 100.0f) h = 100.0f;

    *temp_c = t;
    *humidite_pct = h;
    return CAPTEUR_OK;
}

/* ------------------------------------------------------------------ */
/* Accès I2C                                                          */
/* ------------------------------------------------------------------ */
static HAL_StatusTypeDef lire_regs(uint8_t reg, uint8_t *buf, uint16_t n)
{
    uint8_t sub = (n > 1u) ? (uint8_t)(reg | AUTO_INC) : reg;
    return HAL_I2C_Mem_Read(&PYRO_HTS221_HI2C, HTS221_ADDR, sub, I2C_MEMADD_SIZE_8BIT,
                            buf, n, I2C_TIMEOUT_MS);
}

static HAL_StatusTypeDef ecrire_reg(uint8_t reg, uint8_t val)
{
    return HAL_I2C_Mem_Write(&PYRO_HTS221_HI2C, HTS221_ADDR, reg, I2C_MEMADD_SIZE_8BIT,
                             &val, 1u, I2C_TIMEOUT_MS);
}

capteur_statut_t hts221_init(void)
{
    uint8_t id = 0, c[16];

    s_pret = 0;
    if (lire_regs(REG_WHO_AM_I, &id, 1u) != HAL_OK || id != WHO_AM_I_VAL) {
        return CAPTEUR_ERR_ABSENT;
    }
    /* PD = 1 (actif), BDU = 1 (pas de mélange MSB/LSB), ODR = 00 (one-shot) */
    if (ecrire_reg(REG_CTRL1, 0x84u) != HAL_OK) {
        return CAPTEUR_ERR_ABSENT;
    }
    if (lire_regs(REG_CALIB, c, sizeof c) != HAL_OK) {
        return CAPTEUR_ERR_ABSENT;
    }
    capteur_statut_t st = hts221_calib_decoder(c, &s_cal);
    if (st == CAPTEUR_OK) {
        s_pret = 1;
    }
    return st;
}

capteur_statut_t hts221_lire(float *temp_c, float *humidite_pct)
{
    uint8_t s = 0, d[4];

    if (temp_c == NULL || humidite_pct == NULL) {
        return CAPTEUR_ERR_HORS_PLAGE;
    }
    if (!s_pret) {                       /* re-tentative si la carte a démarré sans lui */
        capteur_statut_t st = hts221_init();
        if (st != CAPTEUR_OK) return st;
    }
    if (ecrire_reg(REG_CTRL2, 0x01u) != HAL_OK) {   /* lance une conversion */
        s_pret = 0;
        return CAPTEUR_ERR_ABSENT;
    }
    uint32_t t0 = HAL_GetTick();
    do {
        if (lire_regs(REG_STATUS, &s, 1u) != HAL_OK) {
            s_pret = 0;
            return CAPTEUR_ERR_ABSENT;
        }
        if ((s & 0x03u) == 0x03u) break;
        if (HAL_GetTick() - t0 > CONV_TIMEOUT_MS) {
            return CAPTEUR_ERR_TIMEOUT;
        }
        HAL_Delay(2);
    } while (1);

    if (lire_regs(REG_HUM_OUT_L, d, 4u) != HAL_OK) {
        s_pret = 0;
        return CAPTEUR_ERR_ABSENT;
    }
    int16_t h_out = (int16_t)((d[1] << 8) | d[0]);
    int16_t t_out = (int16_t)((d[3] << 8) | d[2]);
    return hts221_convertir(&s_cal, h_out, t_out, temp_c, humidite_pct);
}

#if PYRO_AIR_HTS221
/* Façade capteurs.h : en mode démo, l'air vient du HTS221. */
capteur_statut_t capteur_air_lire(float *temp_c, float *humidite_pct)
{
    return hts221_lire(temp_c, humidite_pct);
}
#endif
