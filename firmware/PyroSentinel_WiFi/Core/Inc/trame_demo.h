#ifndef TRAME_DEMO_H
#define TRAME_DEMO_H
#include <stddef.h>
#include "capteurs.h"

/* Identité de l'unité pour la démo (lat/lon en texte : pas de printf float) */
#define TRAME_UNIT_ID   "PU-01"
#define TRAME_MODE      "BALISE"
#define TRAME_LAT       "43.1206"    /* ISEN Toulon, à remplacer si besoin */
#define TRAME_LON       "5.9393"

/* Écrit une trame JSON (une ligne, terminée par \n) dans buf.
 * Renvoie la longueur écrite, ou -1 si buf est trop petit.          */
int trame_formater(char *buf, size_t taille, uint32_t seq, const mesure_t *m);
#endif
