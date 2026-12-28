/* Tests sur PC : voir firmware/README.md (gcc -Istub -I../capteurs -I../demo ... -lm) */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "main.h"
#include "capteurs.h"
#include "config_capteurs.h"
#include "hts221.h"
#include "ds18b20.h"
#include "dht22.h"
#include "sol_capacitif.h"
#include "anemometre.h"
#include "trame_demo.h"

/* ---- faux HTS221 : table de registres ---- */
static uint8_t reg[256];
static int i2c_panne = 0;
static uint32_t tick = 0;
I2C_HandleTypeDef hi2c2;
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef*h, uint16_t a, uint16_t r, uint16_t s, uint8_t*b, uint16_t n, uint32_t t)
{ (void)h;(void)s;(void)t; if (i2c_panne || a != (0x5F<<1)) return HAL_ERROR;
  uint8_t base = (uint8_t)(r & 0x7F); for (uint16_t i=0;i<n;i++) b[i]=reg[base+((r&0x80)?i:0)]; return HAL_OK; }
HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef*h, uint16_t a, uint16_t r, uint16_t s, uint8_t*b, uint16_t n, uint32_t t)
{ (void)h;(void)s;(void)t;(void)n; if (i2c_panne || a != (0x5F<<1)) return HAL_ERROR;
  reg[r]=b[0]; if (r==0x21 && (b[0]&1)) { reg[0x27]=0x03; reg[0x21]=0; } return HAL_OK; }
uint32_t HAL_GetTick(void){ return tick += 1; }
void HAL_Delay(uint32_t d){ tick += d; }

static int echecs = 0;
#define VERIF(c, msg) do { if (c) printf("  ok    %s\n", msg); else { printf("  ECHEC %s\n", msg); echecs++; } } while (0)
static int proche(float a, float b){ return fabsf(a-b) < 0.05f; }

static void hts221_regs(int16_t h_out, int16_t t_out)
{
    memset(reg, 0, sizeof reg);
    reg[0x0F]=0xBC;
    reg[0x30]=80; reg[0x31]=160;            /* H0 = 40 %, H1 = 80 %   */
    reg[0x32]=0x50; reg[0x33]=0x40; reg[0x35]=0x04; /* T0 = 10 °C, T1 = 40 °C */
    reg[0x36]=0xE8; reg[0x37]=0x03;         /* H0_T0_OUT = 1000       */
    reg[0x3A]=0x28; reg[0x3B]=0x23;         /* H1_T0_OUT = 9000       */
    reg[0x3C]=0x30; reg[0x3D]=0xF8;         /* T0_OUT = -2000         */
    reg[0x3E]=0xA0; reg[0x3F]=0x0F;         /* T1_OUT = 4000          */
    reg[0x28]=(uint8_t)h_out; reg[0x29]=(uint8_t)(h_out>>8);
    reg[0x2A]=(uint8_t)t_out; reg[0x2B]=(uint8_t)(t_out>>8);
}

int main(void)
{
    float t, h; char buf[320]; mesure_t m;

    printf("HTS221\n");
    hts221_regs(5000, 1000);
    VERIF(hts221_init()==CAPTEUR_OK, "init (WHO_AM_I + calibrage)");
    VERIF(reg[0x20]==0x84, "CTRL_REG1 = 0x84 (actif, BDU, one-shot)");
    VERIF(capteur_air_lire(&t,&h)==CAPTEUR_OK && proche(t,25.0f) && proche(h,60.0f), "lecture 25,0 °C / 60 %");
    hts221_regs(14000, 1000);  /* 105 % calculé */
    hts221_init();
    VERIF(capteur_air_lire(&t,&h)==CAPTEUR_OK && proche(h,100.0f), "humidité saturée à 100 %");
    reg[0x0F]=0x00;
    VERIF(hts221_init()==CAPTEUR_ERR_ABSENT, "mauvais WHO_AM_I -> ABSENT");
    i2c_panne=1;
    VERIF(capteur_air_lire(&t,&h)==CAPTEUR_ERR_ABSENT, "bus I2C muet -> ABSENT, pas de valeur inventée");
    i2c_panne=0;

    printf("DS18B20\n");
    uint8_t s85[9]={0x50,0x05,0x4B,0x46,0x7F,0xFF,0x0C,0x10,0x1C};
    VERIF(ds18b20_decoder(s85,&t)==CAPTEUR_OK && proche(t,85.0f), "scratchpad de référence -> 85,0 °C, CRC ok");
    s85[0]^=1;
    VERIF(ds18b20_decoder(s85,&t)==CAPTEUR_ERR_CRC, "octet corrompu -> ERR_CRC");
    uint8_t sneg[9]={0x5E,0xFF,0,0,0x7F,0xFF,0x0C,0x10,0}; sneg[8]=ds18b20_crc8(sneg,8);
    VERIF(ds18b20_decoder(sneg,&t)==CAPTEUR_OK && proche(t,-10.125f), "0xFF5E -> -10,1 °C");
    VERIF(capteur_temp_sol_lire(&t)==CAPTEUR_ERR_ABSENT, "non câblé -> ABSENT");

    printf("DHT22\n");
    uint8_t d1[5]={0x02,0x8C,0x01,0x5F,0xEE};
    VERIF(dht22_decoder(d1,&t,&h)==CAPTEUR_OK && proche(h,65.2f) && proche(t,35.1f), "exemple datasheet 65,2 % / 35,1 °C");
    uint8_t d2[5]={0x01,0x90,0x80,0x65,0}; d2[4]=(uint8_t)(d2[0]+d2[1]+d2[2]+d2[3]);
    VERIF(dht22_decoder(d2,&t,&h)==CAPTEUR_OK && proche(t,-10.1f), "température négative -10,1 °C");
    d2[4]++;
    VERIF(dht22_decoder(d2,&t,&h)==CAPTEUR_ERR_CRC, "checksum faux -> ERR_CRC");

    printf("Sol capacitif\n");
    VERIF(sol_brut_vers_pct(12000,12000,6000,&h)==CAPTEUR_OK && proche(h,0.0f), "brut sec -> 0 %");
    VERIF(sol_brut_vers_pct(9000,12000,6000,&h)==CAPTEUR_OK && proche(h,50.0f), "milieu -> 50 %");
    VERIF(sol_brut_vers_pct(16383,12000,6000,&h)==CAPTEUR_ERR_HORS_PLAGE, "saturation ADC -> HORS_PLAGE");

    printf("Anémomètre\n");
    VERIF(vent_impulsions_vers_kmh(10,1000,2.4f,&t)==CAPTEUR_OK && proche(t,24.0f), "10 imp/s -> 24 km/h");
    VERIF(vent_impulsions_vers_kmh(0,1000,2.4f,&t)==CAPTEUR_OK && proche(t,0.0f), "calme -> 0,0 (vraie mesure)");

    printf("Mesure complète + trame\n");
    hts221_regs(5000, 1000); hts221_init();
    VERIF(capteurs_lire_tout(&m)==CAPTEUR_OK, "lire_tout OK avec le seul HTS221");
    VERIF(m.statuts==(ERR_BIT_TEMP_SOL|ERR_BIT_HUM_SOL|ERR_BIT_VENT|ERR_BIT_CO), "err = 29 (tout sauf l'air)");
    int n = trame_formater(buf,sizeof buf,1234,&m);
    printf("        %s", buf);
    VERIF(n>0 && strstr(buf,"\"t_air\":25.0") && strstr(buf,"\"h_air\":60,"), "t_air 1 décimale, h_air entier");
    VERIF(strstr(buf,"\"t_sol\":null") && strstr(buf,"\"co_raw\":null"), "capteurs absents -> null");
    m.temp_air_c=-0.04f; m.statuts=0; m.temp_sol_c=-3.45f; m.humidite_sol_pct=49.5f; m.vent_kmh=0; m.co_brut=412; m.humidite_air_pct=0;
    trame_formater(buf,sizeof buf,1,&m);
    VERIF(strstr(buf,"\"t_air\":0.0") && strstr(buf,"\"t_sol\":-3.5") && strstr(buf,"\"h_sol\":50"), "arrondis (-0,04 -> 0.0 ; -3,45 -> -3.5)");
    VERIF(strstr(buf,"\"co_raw\":412") && strstr(buf,"\"vent_moy\":0.0") && strstr(buf,"\"err\":0}"), "0 réel conservé (vent calme)");
    VERIF(trame_formater(buf,50,1,&m)==-1, "tampon trop petit -> -1");
    FILE *f=fopen("trame_exemple.json","w"); trame_formater(buf,sizeof buf,1234,&m); fputs(buf,f); fclose(f);

    printf("\n%s (%d échec(s))\n", echecs ? "ÉCHEC" : "TOUT EST VERT", echecs);
    return echecs != 0;
}
