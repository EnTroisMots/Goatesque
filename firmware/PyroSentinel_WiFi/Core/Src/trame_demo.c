/**
 * trame_demo.c - mise en forme d'une mesure au format trame v1 (serveur
 * Goatesque de Dimitri, main.py v1.2.1). Sert à la démo USB ; la trame
 * "officielle" reste à Lyne.
 *
 * Règles appliquées (message de Lyne du 06/12) :
 *   °C avec 1 décimale, % en entier, CO brut ADC, vent en km/h (1 décimale)
 *   mesure absente = null (jamais 0 ni -1), err = un bit par capteur en panne.
 * Pas de printf("%f") : newlib-nano ne l'a pas sans -u _printf_float.
 */
#include <stdio.h>
#include <math.h>
#include "trame_demo.h"
#include "config_capteurs.h"

/* "-3.4", "21.0", ... ou "null" */
static void fmt_1dec(char *out, size_t n, float v, int absent)
{
    if (absent || isnan(v)) { snprintf(out, n, "null"); return; }
    long d = (long)(v * 10.0f + (v >= 0.0f ? 0.5f : -0.5f));
    long a = d < 0 ? -d : d;
    snprintf(out, n, "%s%ld.%ld", d < 0 ? "-" : "", a / 10, a % 10);
}

/* entier arrondi ou "null" */
static void fmt_entier(char *out, size_t n, float v, int absent)
{
    if (absent || isnan(v)) { snprintf(out, n, "null"); return; }
    long e = (long)(v + (v >= 0.0f ? 0.5f : -0.5f));
    snprintf(out, n, "%ld", e);
}

int trame_formater(char *buf, size_t taille, uint32_t seq, const mesure_t *m)
{
    char t_sol[12], h_sol[12], t_air[12], h_air[12], co[12], vent[12];
    uint8_t e = m->statuts;

    fmt_1dec  (t_sol, sizeof t_sol, m->temp_sol_c,       e & ERR_BIT_TEMP_SOL);
    fmt_entier(h_sol, sizeof h_sol, m->humidite_sol_pct, e & ERR_BIT_HUM_SOL);
    fmt_1dec  (t_air, sizeof t_air, m->temp_air_c,       e & ERR_BIT_AIR);
    fmt_entier(h_air, sizeof h_air, m->humidite_air_pct, e & ERR_BIT_AIR);
    fmt_1dec  (vent,  sizeof vent,  m->vent_kmh,         e & ERR_BIT_VENT);
    if (e & ERR_BIT_CO) snprintf(co, sizeof co, "null");
    else                snprintf(co, sizeof co, "%u", (unsigned)m->co_brut);

    int n = snprintf(buf, taille,
        "{\"unit_id\":\"%s\",\"seq\":%lu,\"mode\":\"%s\",\"lat\":%s,\"lon\":%s,"
        "\"t_sol\":%s,\"h_sol\":%s,\"t_air\":%s,\"h_air\":%s,"
        "\"co_raw\":%s,\"co_age\":null,\"vent_moy\":%s,\"vent_rafale\":null,"
        "\"batt\":null,\"err\":%u}\n",
        TRAME_UNIT_ID, (unsigned long)seq, TRAME_MODE, TRAME_LAT, TRAME_LON,
        t_sol, h_sol, t_air, h_air, co, vent, (unsigned)e);

    return (n < 0 || (size_t)n >= taille) ? -1 : n;
}
