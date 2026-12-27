/**
 * pyro_wifi.c - PyroSentinel (Riadil) : mesure + envoi HTTP par Wi-Fi.
 *
 * Une tâche FreeRTOS qui, toutes les PYRO_PERIOD_MS :
 *   1. vérifie la connexion Wi-Fi (et se (re)connecte si besoin) ;
 *   2. lit les capteurs (capteurs_lire_tout, HTS221 en démo) ;
 *   3. fabrique la trame JSON (trame_formater, même format que la démo USB) ;
 *   4. l'envoie en POST /api/measures au serveur (socket TCP du module ST67) ;
 *   5. affiche la réponse dans la console et allume la LED verte (OK) ou rouge.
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
#define PYRO_FW_VERSION   "pyro-wifi-0.2"   /* version envoyée au serveur */
#define LED_ALLUMEE       GPIO_PIN_RESET   /* LED de la B-U585 : actives à l'état bas */
#define LED_ETEINTE       GPIO_PIN_SET

extern RNG_HandleTypeDef hrng;

static uint8_t s_ip[4];
static TaskHandle_t s_tache = NULL;                    /* tâche « pyro » (NULL tant que pas lancée) */
static volatile uint32_t s_periode_ms = PYRO_PERIOD_MS; /* période d'envoi, réglable en BLE */
static volatile int s_dernier_code = 0;                 /* dernier code HTTP (ou < 0 si erreur réseau) */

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

/* Envoie la trame en POST /api/measures. Renvoie le code HTTP, ou < 0 si erreur réseau. */
static int http_post(const char *chemin, const char *json, int len, char *statut, char *criticite)
{
  static char req[700];
  static char rep[600];
  int32_t s = W6X_Net_Socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s < 0) return -1;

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
    (void)W6X_Net_Close(s);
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
    (void)W6X_Net_Close(s);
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
  (void)W6X_Net_Close(s);

  int code = -4;                                 /* pas de réponse lisible */
  (void)sscanf(rep, "HTTP/%*s %d", &code);
  extraire(rep, "status", statut, 24);
  extraire(rep, "criticite", criticite, 12);
  return code;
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
  if (code == 200)
  {
    LogInfo("[pyro] boot -> HTTP %d %s (version %s)\n", code, statut, PYRO_FW_VERSION);
    return 1;
  }
  LogError("[pyro] boot -> echec (%d), nouvel essai au prochain cycle\n", code);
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

  static char trame[320];
  mesure_t m;
  char statut[24], criticite[12];

  LogInfo("[pyro] envoi Wi-Fi vers http://%s:%d/api/measures toutes les %u ms\n",
          PYRO_SERVER_IP, PYRO_SERVER_PORT, (unsigned)s_periode_ms);
  for (;;)
  {
    if (!wifi_pret())
    {
      leds(0);
      vTaskDelay(pdMS_TO_TICKS(5000));
      continue;
    }

    /* Une seule fois par démarrage : se présenter au serveur avec la clé */
   static int boot_fait = 0;
   if (!boot_fait)
    {
      boot_fait = envoyer_boot();
      if (!boot_fait) { vTaskDelay(pdMS_TO_TICKS(5000)); continue; }
    }

    capteurs_lire_tout(&m);
    int n = trame_formater(trame, sizeof trame, seq, &m);
    if (n > 0)
    {
      if (trame[n - 1] == '\n') { trame[--n] = '\0'; }
      int code = http_post("/api/measures", trame, n, statut, criticite);
      if (code > 0)
      {
        LogInfo("[pyro] seq=%lu -> HTTP %d %s %s\n", (unsigned long)seq, code, statut, criticite);
      }
      else
      {
        LogError("[pyro] seq=%lu -> echec reseau (%d) : serveur %s:%d joignable ? pare-feu ?\n",
                 (unsigned long)seq, code, PYRO_SERVER_IP, PYRO_SERVER_PORT);
      }
      s_dernier_code = code;
      leds(code == 201 || code == 200);
      seq++;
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

void pyro_wifi_mesurer_maintenant(void)
{
  if (s_tache != NULL) xTaskNotifyGive(s_tache);   /* réveille la tâche avant la fin de la période */
}
