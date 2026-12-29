/* pyro_wifi.h - PyroSentinel : envoi des trames au serveur par Wi-Fi */
#ifndef PYRO_WIFI_H
#define PYRO_WIFI_H
#include <stdint.h>

void     pyro_wifi_start(void);               /* lance la tâche (une seule fois) ; pilote Wi-Fi initialisé */
void     pyro_wifi_set_periode(uint32_t ms);  /* change la période d'envoi */
uint32_t pyro_wifi_get_periode(void);         /* période actuelle, en ms */
int      pyro_wifi_dernier_code(void);        /* dernier code HTTP (0 : aucun envoi, < 0 : erreur réseau) */
void     pyro_wifi_mesurer_maintenant(void);  /* mesure et envoie sans attendre la fin de la période */
int      pyro_wifi_en_attente(void);          /* nombre de mesures dans la file, pas encore envoyées */
#endif
