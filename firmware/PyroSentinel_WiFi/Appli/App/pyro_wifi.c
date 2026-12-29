/**
 * pyro_wifi.c - PyroSentinel (Riadil) : mesure + envoi HTTP par Wi-Fi.
 *
 * Une tâche FreeRTOS qui, toutes les PYRO_PERIOD_MS :
 *   1. lit les capteurs (capteurs_lire_tout, HTS221 en démo), MÊME SANS Wi-Fi ;
 *   2. range la mesure dans une file d'attente (PYRO_FILE_TAILLE mesures max) ;
 *   3. vérifie la connexion Wi-Fi (et se (re)connecte si besoin) ;
 *   4. envoie la file, de la plus ancienne à la plus récente, en POST /api/measures
 *      (trame JSON de trame_formater + champ "retard" en secondes si la mesure est ancienne) ;
 *   5. affiche les réponses dans la console ; LED verte si tout est parti, rouge sinon.
 *
 * Si l'envoi échoue (réseau coupé, serveur en panne 5xx), la mesure reste dans la
 * file et on réessaie au tour suivant : on ne perd plus de mesure. Si la file est
 * pleine, la plus ancienne est jetée (message « file pleine »).
 *
 * Depuis le 23/12 : lancée par la commande BLE « ACTIVER » (pyro_ble.c) ;
 * période réglable et mesure immédiate possibles depuis le téléphone.
 */
#include <stdio.h>
#include <string.h>
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "w6x_api.h"
#include "logging.h"
#include "capteurs.h"
#include "trame_demo.h"
#include "pyro_config.h"
#include "pyro_wifi.h"

#define PYRO_TASK_STACK   4096U       /* octets */
#define PYRO_TASK_PRIO    20
#define PYRO_FW_VERSION   "pyro-wifi-0.3"   /* version envoyée au serveur */
#define LED_ALLUMEE       GPIO_PIN_RESET   /* LED de la B-U585 : actives à l'état bas */
#define LED_ETEINTE       GPIO_PIN_SET

#ifndef PYRO_FILE_TAILLE
#define PYRO_FILE_TAILLE  50U         /* nombre de mesures gardées en attente d'envoi */
#endif
#define PYRO_MAX_ECHECS_SOCKET     3  /* échecs -1 de suite avant reconnexion forcée */
#define PYRO_MAX_ECHECS_CONNEXION  6  /* échecs -2 de suite avant reconnexion forcée */

extern RNG_HandleTypeDef hrng;

static uint8_t s_ip[4];
static TaskHandle_t s_tache = NULL;                    /* tâche « pyro » (NULL tant que pas lancée) */
static volatile uint32_t s_periode_ms = PYRO_PERIOD_MS; /* période d'envoi, réglable en BLE */
static volatile int s_dernier_code = 0;                 /* dernier code HTTP (ou < 0 si erreur réseau) */

/* File d'attente circulaire (tableau fixe, pas de malloc) :
   s_tete = case de la plus ancienne mesure, s_nb = nombre de mesures rangées. */
typedef struct
{
  uint32_t   seq;          /* numéro attribué au moment de la mesure */
  mesure_t   m;            /* valeurs des capteurs */
  TickType_t t_mesure;     /* heure de la mesure (en ticks FreeRTOS) */
} element_file_t;

static element_file_t s_file[PYRO_FILE_TAILLE];
static uint32_t s_tete = 0;
static volatile uint32_t s_nb = 0;

/* Échecs réseau consécutifs (remis à 0 dès qu'on reçoit une réponse HTTP) :
   le module garde parfois l'état « connecté » alors que le partage de connexion a disparu. */
static int s_echecs_socket = 0;      /* code -1 : W6X_Net_Socket impossible */
static int s_echecs_connexion = 0;   /* code -2 : serveur injoignable */
static int s_reco_pour_socket = 0;   /* 1 : une reconnexion Wi-Fi a déjà été tentée pour des -1 */

/* Le pilote ST ne libère pas un socket dont la connexion a échoué : W6X_Net_Close ne fait
   rien tant que le socket n'est pas « connecté ». Le pilote n'a que 6 sockets : après
   6 échecs, plus aucun socket. On garde donc ce socket et on le réutilise au prochain essai. */
static int32_t s_socket_reserve = -1;  /* -1 : aucun socket en réserve */
static int s_reseau_hs = 0;            /* 1 : partie réseau à réinitialiser (W6X_Net_Init raté) */

static void leds(int ok)
{
  HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin, ok ? LED_ALLUMEE : LED_ETEINTE);
  HAL_GPIO_WritePin(LED_RED_GPIO_Port,   LED_RED_Pin,   ok ? LED_ETEINTE : LED_ALLUMEE);
}

/* 1 si la carte a une adresse IP, sinon tente une connexion (20 s max) */
static int wifi_pret(void)
{
  W6X_WiFi_StaStateType_e etat;
  W6X_WiFi_Connect_t info;

  if (W6X_WiFi_Station_GetState(&etat, &info) == W6X_STATUS_OK && etat == W6X_WIFI_STATE_STA_GOT_IP)
  {
    return 1;
  }
  W6X_WiFi_Connect_Opts_t opts;
  memset(&opts, 0, sizeof opts);
  strncpy((char *)opts.SSID, PYRO_WIFI_SSID, W6X_WIFI_MAX_SSID_SIZE);
  strncpy((char *)opts.Password, PYRO_WIFI_PASSWORD, W6X_WIFI_MAX_PASSWORD_SIZE);

  LogInfo("[pyro] connexion au Wi-Fi \"%s\"...\n", PYRO_WIFI_SSID);
  if (W6X_WiFi_Connect(&opts) != W6X_STATUS_OK)
  {
    LogError("[pyro] connexion Wi-Fi impossible (nom, mot de passe, 2,4 GHz ?)\n");
    return 0;
  }
  for (int i = 0; i < 40; i++)
  {
    vTaskDelay(pdMS_TO_TICKS(500));
    if (W6X_WiFi_Station_GetState(&etat, &info) == W6X_STATUS_OK && etat == W6X_WIFI_STATE_STA_GOT_IP)
    {
      LogInfo("[pyro] Wi-Fi OK, adresse IP obtenue\n");
      return 1;
    }
  }
  LogError("[pyro] pas d'adresse IP (DHCP)\n");
  return 0;
}

/* Copie la valeur texte de "cle":"valeur" trouvée dans src */
static void extraire(const char *src, const char *cle, char *dst, size_t taille)
{
  char motif[32];
  dst[0] = '\0';
  snprintf(motif, sizeof motif, "\"%s\":\"", cle);
  const char *p = strstr(src, motif);
  if (p == NULL) return;
  p += strlen(motif);
  size_t i = 0;
  while (p[i] != '\0' && p[i] != '"' && i + 1 < taille) { dst[i] = p[i]; i++; }
  dst[i] = '\0';
}

/* Ferme un socket et affiche le code de W6X_Net_Close s'il échoue */
static void fermer_socket(int32_t s)
{
  int32_t r = W6X_Net_Close(s);
  if (r != 0)
  {
    LogWarn("[pyro] W6X_Net_Close(socket %ld) a echoue : code %ld\n", (long)s, (long)r);
  }
}

/* Envoie la trame en POST /api/measures. Renvoie le code HTTP, ou < 0 si erreur réseau
   (-1 pas de socket, -2 serveur injoignable, -3 envoi impossible, -4 réponse illisible,
   -5 partie réseau pas prête). */
static int http_post(const char *chemin, const char *json, int len, char *statut, char *criticite)
{
  static char req[700];
  static char rep[600];
  if (s_reseau_hs) return -5;                    /* pas d'appel au pilote réseau tant qu'il n'est pas prêt */

  int32_t s;
  if (s_socket_reserve >= 0)
  {
    s = s_socket_reserve;                        /* on réutilise le socket du dernier Connect raté */
    s_socket_reserve = -1;
  }
  else
  {
    s = W6X_Net_Socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s < 0) return -1;
  }

  int32_t delai_ms = 3000;
  (void)W6X_Net_Setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &delai_ms, sizeof delai_ms);

  struct sockaddr_in adr;
  memset(&adr, 0, sizeof adr);
  adr.sin_len = sizeof adr;
  adr.sin_family = AF_INET;
  adr.sin_port = PP_HTONS(PYRO_SERVER_PORT);
  memcpy(adr.sin_addr.s4_addr, s_ip, 4);
  if (W6X_Net_Connect(s, (struct sockaddr *)&adr, sizeof adr) != 0)
  {
    /* Pas de W6X_Net_Close ici : il ne libérerait rien. On garde le socket pour la prochaine fois. */
    s_socket_reserve = s;
    return -2;                                   /* serveur injoignable */
  }

  int n = snprintf(req, sizeof req,
          	  	   "POST %s HTTP/1.1\r\n"
                   "Host: %s:%d\r\n"
                   "Content-Type: application/json\r\n"
		  	  	   "X-Fw: " PYRO_FW_VERSION "\r\n"
                   "%s%s%s"
                   "Content-Length: %d\r\n"
                   "Connection: close\r\n\r\n%s",
                   chemin, PYRO_SERVER_IP, PYRO_SERVER_PORT,
                   (PYRO_UNIT_KEY[0] != '\0') ? "X-Unit-Key: " : "",
                   PYRO_UNIT_KEY,
                   (PYRO_UNIT_KEY[0] != '\0') ? "\r\n" : "",
                   len, json);
  if (n <= 0 || n >= (int)sizeof req || W6X_Net_Send(s, req, (size_t)n, 0) != n)
  {
    fermer_socket(s);
    return -3;                                   /* envoi impossible */
  }

  int total = 0;
  for (;;)
  {
    ssize_t r = W6X_Net_Recv(s, rep + total, sizeof rep - 1U - (size_t)total, 0);
    if (r <= 0) break;                           /* fin ou délai dépassé */
    total += (int)r;
    if (total >= (int)sizeof rep - 1) break;
  }
  rep[total] = '\0';
  fermer_socket(s);

  int code = -4;                                 /* pas de réponse lisible */
  (void)sscanf(rep, "HTTP/%*s %d", &code);
  extraire(rep, "status", statut, 24);
  extraire(rep, "criticite", criticite, 12);
  return code;
}

/* Remise à zéro de la partie réseau du pilote (tous ses sockets), sans redémarrer
   la carte : la file d'attente est en RAM et serait perdue. On coupe d'abord le Wi-Fi,
   comme au démarrage ; wifi_pret() se reconnectera au tour suivant. */
static void reseau_remettre_a_zero(void)
{
  LogWarn("[pyro] sockets bloques, remise a zero de la partie reseau\n");
  (void)W6X_WiFi_Disconnect(0);                  /* peut échouer si déjà déconnecté : sans gravité */
  W6X_Net_DeInit();
  s_socket_reserve = -1;                         /* l'ancien tableau de sockets n'existe plus */
  if (W6X_Net_Init() != W6X_STATUS_OK)
  {
    LogError("[pyro] W6X_Net_Init a echoue, nouvel essai au prochain cycle\n");
    s_reseau_hs = 1;
  }
}

/* À appeler après chaque http_post. Compte les échecs réseau de suite et, au-delà du seuil,
   coupe le Wi-Fi (reconnexion forcée). Si les sockets manquent encore après une reconnexion,
   remet à zéro la partie réseau. Renvoie 1 si on a coupé (il faudra refaire le boot), sinon 0. */
static int surveiller_reseau(int code)
{
  if (code > 0)                                  /* le serveur a répondu : le réseau marche */
  {
    s_echecs_socket = 0;
    s_echecs_connexion = 0;
    s_reco_pour_socket = 0;
    return 0;
  }
  if (code == -1) s_echecs_socket++;
  if (code == -2) s_echecs_connexion++;

  if (s_echecs_socket >= PYRO_MAX_ECHECS_SOCKET && s_reco_pour_socket)
  {
    reseau_remettre_a_zero();                    /* la reconnexion Wi-Fi n'a pas suffi */
    s_reco_pour_socket = 0;
  }
  else if (s_echecs_socket >= PYRO_MAX_ECHECS_SOCKET || s_echecs_connexion >= PYRO_MAX_ECHECS_CONNEXION)
  {
    /* On coupe le Wi-Fi nous-mêmes. Au tour suivant, wifi_pret() verra « pas connecté »
       et relancera une vraie connexion. */
    LogWarn("[pyro] reseau perdu, reconnexion forcee\n");
    if (W6X_WiFi_Disconnect(0) != W6X_STATUS_OK)   /* 0 : garder les identifiants Wi-Fi */
    {
      LogError("[pyro] deconnexion Wi-Fi refusee par le module\n");
    }
    if (s_echecs_socket >= PYRO_MAX_ECHECS_SOCKET) s_reco_pour_socket = 1;
  }
  else
  {
    return 0;
  }
  s_echecs_socket = 0;
  s_echecs_connexion = 0;
  return 1;
}

/* Enregistre la carte auprès du serveur : version du firmware + clé (X-Unit-Key).
   Renvoie 1 si le serveur a accepté (HTTP 200), sinon 0. */
static int envoyer_boot(void)
{
  static char corps[160];
  char statut[24], criticite[12];
  int n = snprintf(corps, sizeof corps,
                   "{\"v\":1,\"unit_id\":\"%s\",\"fw\":\"%s\",\"lat\":%s,\"lon\":%s}",
                   TRAME_UNIT_ID, PYRO_FW_VERSION, TRAME_LAT, TRAME_LON);
  if (n <= 0 || n >= (int)sizeof corps) return 0;

  int code = http_post("/api/units/boot", corps, n, statut, criticite);
  (void)surveiller_reseau(code);                 /* les échecs du boot comptent aussi */
  if (code == 200)
  {
    LogInfo("[pyro] boot -> HTTP %d %s (version %s)\n", code, statut, PYRO_FW_VERSION);
    return 1;
  }
  LogError("[pyro] boot -> echec (%d), nouvel essai au prochain cycle\n", code);
  return 0;
}


/* Range une mesure au bout de la file. File pleine : on jette la plus ancienne. */
static void file_ajouter(uint32_t seq, const mesure_t *m)
{
  if (s_nb >= PYRO_FILE_TAILLE)
  {
    LogWarn("[pyro] file pleine, mesure seq=%lu perdue\n", (unsigned long)s_file[s_tete].seq);
    s_tete = (s_tete + 1U) % PYRO_FILE_TAILLE;
    s_nb--;
  }
  uint32_t i = (s_tete + s_nb) % PYRO_FILE_TAILLE;   /* première case libre après la dernière */
  s_file[i].seq = seq;
  s_file[i].m = *m;
  s_file[i].t_mesure = xTaskGetTickCount();
  s_nb++;
}

/* Enlève la plus ancienne mesure de la file */
static void file_retirer(void)
{
  s_tete = (s_tete + 1U) % PYRO_FILE_TAILLE;
  s_nb--;
}

/* Ajoute ,"retard":<s> juste avant la '}' finale de la trame (de longueur n).
   Renvoie la nouvelle longueur, ou n inchangé s'il n'y a pas la place. */
static int ajouter_retard(char *buf, size_t taille, int n, uint32_t retard_s)
{
  char ajout[24];
  int k = snprintf(ajout, sizeof ajout, ",\"retard\":%lu}", (unsigned long)retard_s);
  if (n < 1 || buf[n - 1] != '}' || k <= 0 || (size_t)(n - 1 + k) >= taille) return n;
  memcpy(buf + n - 1, ajout, (size_t)k + 1U);    /* écrase la '}' ; +1 : copie aussi le '\0' */
  return n - 1 + k;
}

/* Envoie la file, de la plus ancienne à la plus récente.
   S'arrête à la première erreur réseau ou 5xx : le reste attend le tour suivant.
   Renvoie 1 si une reconnexion Wi-Fi a été forcée (il faudra refaire le boot), sinon 0. */
static int envoyer_file(void)
{
  static char trame[320];
  char statut[24], criticite[12];
  char txt_retard[20];

  while (s_nb > 0)
  {
    element_file_t *e = &s_file[s_tete];

    /* Âge de la mesure : ticks écoulés -> ms (portTICK_PERIOD_MS) -> secondes.
       Calcul en 64 bits pour ne pas déborder ; la soustraction marche même si le compteur repart à 0. */
    TickType_t ecart = xTaskGetTickCount() - e->t_mesure;
    uint32_t retard_s = (uint32_t)(((uint64_t)ecart * portTICK_PERIOD_MS) / 1000U);

    int n = trame_formater(trame, sizeof trame, e->seq, &e->m);
    if (n <= 0)
    {
      LogError("[pyro] seq=%lu -> trame impossible a fabriquer, abandonnee\n", (unsigned long)e->seq);
      file_retirer();
      continue;
    }
    if (trame[n - 1] == '\n') { trame[--n] = '\0'; }

    txt_retard[0] = '\0';
    if (retard_s >= 1U)
    {
      int n2 = ajouter_retard(trame, sizeof trame, n, retard_s);
      if (n2 != n) snprintf(txt_retard, sizeof txt_retard, " retard=%lus", (unsigned long)retard_s);
      n = n2;
    }

    int code = http_post("/api/measures", trame, n, statut, criticite);
    s_dernier_code = code;
    int coupe = surveiller_reseau(code);         /* 1 si le Wi-Fi vient d'être coupé */

    if (code == 200 || code == 201)
    {
      LogInfo("[pyro] seq=%lu -> HTTP %d %s %s%s\n",
              (unsigned long)e->seq, code, statut, criticite, txt_retard);
      file_retirer();
    }
    else if (code >= 400 && code < 500)
    {
      /* Le serveur refuse cette trame (clé 401, données 422...) : la renvoyer ne servirait à rien */
      LogError("[pyro] seq=%lu -> HTTP %d refusee par le serveur, mesure abandonnee\n",
               (unsigned long)e->seq, code);
      file_retirer();
    }
    else
    {
      /* Erreur réseau (< 0), serveur en panne (5xx) ou réponse inattendue : on garde tout */
      if (code < 0)
      {
        LogError("[pyro] seq=%lu -> echec reseau (%d) : serveur %s:%d joignable ? pare-feu ?\n",
                 (unsigned long)e->seq, code, PYRO_SERVER_IP, PYRO_SERVER_PORT);
      }
      else
      {
        LogError("[pyro] seq=%lu -> HTTP %d, nouvel essai au prochain cycle\n",
                 (unsigned long)e->seq, code);
      }
      return coupe;
    }
  }
  return 0;
}

static void pyro_task(void *arg)
{
  (void)arg;
  unsigned a, b, c, d;
  if (sscanf(PYRO_SERVER_IP, "%u.%u.%u.%u", &a, &b, &c, &d) == 4)
  {
    s_ip[0] = (uint8_t)a; s_ip[1] = (uint8_t)b; s_ip[2] = (uint8_t)c; s_ip[3] = (uint8_t)d;
  }

  if (capteurs_init() != CAPTEUR_OK)
  {
    LogWarn("[pyro] aucun capteur detecte (HTS221 ?)\n");
  }

  uint32_t seq = 0;                              /* départ aléatoire : pas de faux doublons */
  if (HAL_RNG_GenerateRandomNumber(&hrng, &seq) == HAL_OK) seq &= 0x00FFFFFFu;

  mesure_t m;
  int boot_fait = 0;                             /* enregistrement /api/units/boot réussi ? */

  LogInfo("[pyro] envoi Wi-Fi vers http://%s:%d/api/measures toutes les %u ms\n",
          PYRO_SERVER_IP, PYRO_SERVER_PORT, (unsigned)s_periode_ms);
  for (;;)
  {
    /* 1. On mesure toujours, même sans Wi-Fi, et on range la mesure dans la file */
    capteurs_lire_tout(&m);
    file_ajouter(seq, &m);
    seq++;

    /* Partie réseau à refaire (W6X_Net_Init raté après une remise à zéro) ? */
    if (s_reseau_hs && W6X_Net_Init() == W6X_STATUS_OK)
    {
      LogInfo("[pyro] partie reseau reinitialisee\n");
      s_reseau_hs = 0;
    }

    /* 2. On envoie seulement si le Wi-Fi marche et que la carte s'est présentée au serveur */
    if (wifi_pret())
    {
      if (!boot_fait)
      {
        boot_fait = envoyer_boot();              /* une fois par démarrage et après chaque coupure */
      }
      if (boot_fait && envoyer_file())
      {
        boot_fait = 0;                           /* reconnexion forcée : le serveur a pu redémarrer */
      }
    }

    /* 3. LED verte : tout est parti ; rouge : des mesures attendent encore */
    leds(s_nb == 0U);
    if (s_nb > 0U)
    {
      LogInfo("[pyro] %lu mesure(s) en attente d'envoi\n", (unsigned long)s_nb);
    }

    /* Attend la période, ou moins si pyro_wifi_mesurer_maintenant() nous réveille */
    (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(s_periode_ms));
  }
}

void pyro_wifi_start(void)
{
  if (s_tache != NULL) return;                  /* déjà lancée : on ne crée pas une 2e tâche */
  if (xTaskCreate(pyro_task, "pyro", PYRO_TASK_STACK >> 2U, NULL, PYRO_TASK_PRIO, &s_tache) != pdPASS)
  {
    s_tache = NULL;
    LogError("[pyro] creation de la tache impossible\n");
  }
}

void pyro_wifi_set_periode(uint32_t ms)  { s_periode_ms = ms; }
uint32_t pyro_wifi_get_periode(void)     { return s_periode_ms; }
int pyro_wifi_dernier_code(void)         { return s_dernier_code; }
int pyro_wifi_en_attente(void)           { return (int)s_nb; }

void pyro_wifi_mesurer_maintenant(void)
{
  if (s_tache != NULL) xTaskNotifyGive(s_tache);   /* réveille la tâche avant la fin de la période */
}
