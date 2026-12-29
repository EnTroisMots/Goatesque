/**
 * pyro_ble.c - PyroSentinel (Riadil) : mise en service de l'unité par Bluetooth (BLE).
 *
 * Au démarrage, la carte se rend visible en Bluetooth sous le nom PYRO_BLE_NOM.
 * Le téléphone (nRF Connect aujourd'hui, PyroMap plus tard) s'y connecte et
 * envoie des commandes texte. La carte répond par notification.
 *
 *   Service FF00 « PyroSentinel »
 *     FF01 « statut »   : lecture + notification (carte -> téléphone)
 *     FF02 « commande » : écriture               (téléphone -> carte)
 *
 *   Commandes (majuscules ou minuscules) :
 *     ACTIVER        lance le mode BALISE (mesure + envoi Wi-Fi périodique)
 *     ETAT           renvoie l'état de l'unité
 *     MESURE         mesure et envoie tout de suite (unité activée)
 *     ADMIN <code>   passe en mode admin si le code est bon
 *     PERIODE=<s>    (admin) période d'envoi en secondes, 5 à 3600
 *     FIN            quitte le mode admin
 *
 * Organisation : le pilote ST appelle pyro_ble_evenement() depuis sa propre tâche.
 * On n'y fait rien de long : on copie l'événement dans une file (queue) FreeRTOS,
 * et la tâche « pyro_ble » le traite à son rythme.
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "w6x_api.h"
#include "logging.h"
#include "pyro_config.h"
#include "pyro_wifi.h"
#include "pyro_ble.h"

#ifndef PYRO_BLE_NOM
#define PYRO_BLE_NOM      "PYRO-PU-01"
#endif
#ifndef PYRO_ADMIN_CODE
#define PYRO_ADMIN_CODE   "0000"
#endif

/* Numéros (index) du service et des caractéristiques dans le module */
#define SRV_PYRO          0U
#define CH_STATUT         0U
#define CH_COMMANDE       1U

#define BLE_TASK_STACK    3072U      /* octets */
#define BLE_TASK_PRIO     20
#define CMD_MAX           63U        /* longueur max d'une commande */

/* Ce que la tâche peut recevoir dans sa file */
typedef enum { EVT_CONNECTE, EVT_DECONNECTE, EVT_NOTIF_ON, EVT_NOTIF_OFF, EVT_COMMANDE, EVT_LECTURE } evt_type_t;

typedef struct
{
  evt_type_t type;
  uint8_t    conn;                   /* numéro de connexion BLE */
  char       texte[CMD_MAX + 1U];    /* commande reçue (EVT_COMMANDE) */
} evt_t;

static QueueHandle_t s_file;         /* file d'événements pilote -> tâche */
static uint8_t *s_buf;               /* tampon de réception du pilote */
static size_t   s_buf_taille;

static uint8_t  s_conn;              /* connexion en cours */
static int      s_connecte;          /* 1 si un téléphone est connecté */
static int      s_notif;             /* 1 si le téléphone est abonné à FF01 */
static int      s_admin;             /* 1 en mode admin */
static int      s_actif;             /* 1 une fois l'unité activée */
static char     s_dernier[128] = "PRET";   /* dernier message, servi en lecture */

/* ---------- Carte -> téléphone ---------- */

/* Formate un message, l'affiche dans la console et l'envoie en notification sur FF01 */
static void notifier(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  (void)vsnprintf(s_dernier, sizeof s_dernier, fmt, ap);
  va_end(ap);

  LogInfo("[ble] -> %s\n", s_dernier);
  if (s_connecte && s_notif)
  {
    uint32_t envoye = 0;
    (void)W6X_Ble_ServerNotify(s_conn, SRV_PYRO, CH_STATUT, s_dernier,
                               (uint32_t)strlen(s_dernier), &envoye, 1000);
  }
}

/* ---------- Téléphone -> carte ---------- */

static void traiter_commande(char *cmd)
{
  /* Nettoyage : retire fin de ligne / espaces, passe en majuscules */
  size_t n = strlen(cmd);
  while (n > 0U && (cmd[n - 1U] == '\r' || cmd[n - 1U] == '\n' || cmd[n - 1U] == ' ')) { cmd[--n] = '\0'; }
  for (size_t i = 0; i < n; i++) { cmd[i] = (char)toupper((unsigned char)cmd[i]); }
  LogInfo("[ble] <- %s\n", cmd);

  if (strcmp(cmd, "ACTIVER") == 0)
  {
    if (s_actif) { notifier("DEJA ACTIVE"); return; }
    pyro_wifi_start();                   /* lance la tâche mesure + envoi Wi-Fi */
    s_actif = 1;
    notifier("OK ACTIVE (BALISE, %lu s)", (unsigned long)(pyro_wifi_get_periode() / 1000U));
  }
  else if (strcmp(cmd, "ETAT") == 0)
  {
    notifier("ETAT actif=%d admin=%d periode=%lus http=%d",
             s_actif, s_admin, (unsigned long)(pyro_wifi_get_periode() / 1000U), pyro_wifi_dernier_code());
  }
  else if (strcmp(cmd, "MESURE") == 0)
  {
    if (!s_actif) { notifier("ERR PAS ACTIVE"); return; }
    pyro_wifi_mesurer_maintenant();
    notifier("OK MESURE");
  }
  else if (strncmp(cmd, "ADMIN ", 6) == 0)
  {
    if (strcmp(cmd + 6, PYRO_ADMIN_CODE) == 0) { s_admin = 1; notifier("OK ADMIN"); }
    else                                       { s_admin = 0; notifier("ERR CODE"); }
  }
  else if (strcmp(cmd, "FIN") == 0)
  {
    s_admin = 0;
    notifier("OK FIN ADMIN");
  }
  else if (strncmp(cmd, "PERIODE=", 8) == 0)
  {
    if (!s_admin) { notifier("ERR ADMIN REQUIS"); return; }
    long s = strtol(cmd + 8, NULL, 10);
    if (s < 5 || s > 3600) { notifier("ERR PERIODE (5 a 3600 s)"); return; }
    pyro_wifi_set_periode((uint32_t)s * 1000U);
    notifier("OK PERIODE %ld s", s);
  }
  else
  {
    notifier("ERR COMMANDE INCONNUE");
  }
}

/* ---------- Mise en route du Bluetooth ---------- */

static int ble_configurer(void)
{
  char nom[W6X_BLE_DEVICE_NAME_SIZE] = {0};
  (void)strncpy(nom, PYRO_BLE_NOM, sizeof nom - 1U);

  if (W6X_Ble_Init(W6X_BLE_MODE_SERVER, s_buf, s_buf_taille) != W6X_STATUS_OK)  { LogError("[ble] init\n"); return 0; }
  if (W6X_Ble_SetDeviceName(nom) != W6X_STATUS_OK)                               { LogError("[ble] nom\n"); return 0; }
  if (W6X_Ble_CreateService(SRV_PYRO, "FF00", W6X_BLE_UUID_TYPE_16) != W6X_STATUS_OK) { LogError("[ble] service\n"); return 0; }
  if (W6X_Ble_CreateCharacteristic(SRV_PYRO, CH_STATUT, "FF01", W6X_BLE_UUID_TYPE_16,
                                   W6X_BLE_CHAR_PROP_READ | W6X_BLE_CHAR_PROP_NOTIFY,
                                   W6X_BLE_CHAR_PERM_READ) != W6X_STATUS_OK)      { LogError("[ble] FF01\n"); return 0; }
  if (W6X_Ble_CreateCharacteristic(SRV_PYRO, CH_COMMANDE, "FF02", W6X_BLE_UUID_TYPE_16,
                                   W6X_BLE_CHAR_PROP_WRITE_WITH_RESP | W6X_BLE_CHAR_PROP_WRITE_WITHOUT_RESP,
                                   W6X_BLE_CHAR_PERM_WRITE) != W6X_STATUS_OK)     { LogError("[ble] FF02\n"); return 0; }
  if (W6X_Ble_RegisterCharacteristics() != W6X_STATUS_OK)                        { LogError("[ble] enregistrement\n"); return 0; }
  if (W6X_Ble_AdvStart() != W6X_STATUS_OK)                                       { LogError("[ble] annonce\n"); return 0; }

  LogInfo("[ble] visible sous le nom \"%s\" (service FF00), en attente d'activation\n", nom);
  return 1;
}

static void ble_task(void *arg)
{
  (void)arg;
  if (!ble_configurer())
  {
    LogError("[ble] Bluetooth indisponible, tache arretee\n");
    vTaskDelete(NULL);
  }

  evt_t e;
  for (;;)
  {
    if (xQueueReceive(s_file, &e, portMAX_DELAY) != pdTRUE) continue;

    switch (e.type)
    {
      case EVT_CONNECTE:
        s_connecte = 1;
        s_conn = e.conn;
        LogInfo("[ble] telephone connecte\n");
        break;

      case EVT_DECONNECTE:
        s_connecte = 0;
        s_notif = 0;
        s_admin = 0;                     /* sécurité : le mode admin ne survit pas à la déconnexion */
        LogInfo("[ble] telephone deconnecte, de nouveau visible\n");
        (void)W6X_Ble_AdvStart();
        break;

      case EVT_NOTIF_ON:
        s_notif = 1;
        notifier("PRET %s actif=%d", PYRO_BLE_NOM, s_actif);
        break;

      case EVT_NOTIF_OFF:
        s_notif = 0;
        break;

      case EVT_COMMANDE:
        traiter_commande(e.texte);
        break;

      case EVT_LECTURE:
      {
        uint32_t envoye = 0;
        (void)W6X_Ble_ServerSetReadData(SRV_PYRO, CH_STATUT, s_dernier,
                                        (uint32_t)strlen(s_dernier), &envoye, 1000);
        break;
      }
    }
  }
}

/* ---------- Fonctions publiques ---------- */

void pyro_ble_start(uint8_t *buf, size_t taille)
{
  s_buf = buf;
  s_buf_taille = taille;
  s_file = xQueueCreate(8, sizeof(evt_t));
  if (s_file == NULL ||
      xTaskCreate(ble_task, "pyro_ble", BLE_TASK_STACK >> 2U, NULL, BLE_TASK_PRIO, NULL) != pdPASS)
  {
    LogError("[ble] creation de la tache impossible\n");
  }
}

/* Appelée par le pilote ST (sa tâche) : on trie et on range dans la file, sans attendre */
void pyro_ble_evenement(W6X_event_id_t id, void *args)
{
  if (s_file == NULL) return;
  W6X_Ble_CbParamData_t *p = (W6X_Ble_CbParamData_t *)args;
  evt_t e;
  memset(&e, 0, sizeof e);

  switch (id)
  {
    case W6X_BLE_EVT_CONNECTED_ID:
      e.type = EVT_CONNECTE;
      e.conn = p->remote_ble_device.conn_handle;
      break;

    case W6X_BLE_EVT_DISCONNECTED_ID:
      e.type = EVT_DECONNECTE;
      break;

    case W6X_BLE_EVT_NOTIFICATION_STATUS_ENABLED_ID:
      if (p->service_idx != SRV_PYRO || p->charac_idx != CH_STATUT) return;
      e.type = EVT_NOTIF_ON;
      break;

    case W6X_BLE_EVT_NOTIFICATION_STATUS_DISABLED_ID:
      if (p->service_idx != SRV_PYRO || p->charac_idx != CH_STATUT) return;
      e.type = EVT_NOTIF_OFF;
      break;

    case W6X_BLE_EVT_WRITE_ID:
    {
      if (p->service_idx != SRV_PYRO || p->charac_idx != CH_COMMANDE || s_buf == NULL) return;
      uint32_t n = p->available_data_length;
      if (n > CMD_MAX) n = CMD_MAX;
      memcpy(e.texte, s_buf, n);         /* copie AVANT que main_app.c n'efface le tampon */
      e.texte[n] = '\0';
      e.type = EVT_COMMANDE;
      break;
    }

    case W6X_BLE_EVT_READ_ID:
      if (p->service_idx != SRV_PYRO || p->charac_idx != CH_STATUT) return;
      e.type = EVT_LECTURE;
      break;

    default:
      return;                            /* les autres événements ne nous concernent pas */
  }
  (void)xQueueSend(s_file, &e, 0);
}
