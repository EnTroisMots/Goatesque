/**
 * main_extrait.c - à recopier dans Core/Src/main.c (sections USER CODE).
 * Pré-requis CubeMX (projet B-U585I-IOT02A) :
 *   - I2C2 activé, PH4 = SCL, PH5 = SDA, Standard mode 100 kHz
 *     (les capteurs internes ont déjà leurs résistances de tirage sur la carte)
 *   - RNG activé (pour le seq de départ, voir plus bas)
 *   - USART1 activé (PA9 TX / PA10 RX = port COM virtuel du ST-LINK), 115200 8N1
 * Ajouter firmware/capteurs et firmware/demo aux chemins d'include et sources.
 */

/* USER CODE BEGIN Includes */
#include <string.h>
#include "capteurs.h"
#include "trame_demo.h"
/* USER CODE END Includes */

/* USER CODE BEGIN 2 */
  static const char msg_boot[] = "# PyroSentinel demo HTS221 - demarrage\r\n";
  HAL_UART_Transmit(&huart1, (uint8_t *)msg_boot, sizeof msg_boot - 1, 100);
  if (capteurs_init() != CAPTEUR_OK) {
    static const char msg_err[] = "# aucun capteur detecte (HTS221 ?)\r\n";
    HAL_UART_Transmit(&huart1, (uint8_t *)msg_err, sizeof msg_err - 1, 100);
  }
  /* ATTENTION : le serveur ignore une trame dont (unit_id, seq) existe déjà
   * ("duplicate_ignored"). Si seq repart à 0 à chaque reset, les trames
   * suivant un reset sont jetées en silence. Parade démo : partir d'une
   * valeur aléatoire (RNG activé dans CubeMX). Solution durable à décider
   * avec Lyne/Dimitri (seq en flash, ou boot_id dans la trame).          */
  uint32_t seq = 0;
  if (HAL_RNG_GenerateRandomNumber(&hrng, &seq) == HAL_OK) {
    seq &= 0x00FFFFFFu;                 /* reste lisible et < 2^31 */
  }
  mesure_t m;
  char ligne[320];
/* USER CODE END 2 */

  /* Dans la boucle while (1) : */
/* USER CODE BEGIN 3 */
    capteurs_lire_tout(&m);              /* les bits de m.statuts disent qui a répondu */
    int n = trame_formater(ligne, sizeof ligne, seq++, &m);
    if (n > 0) {
      HAL_UART_Transmit(&huart1, (uint8_t *)ligne, (uint16_t)n, 200);
    }
    HAL_Delay(5000);                     /* une trame toutes les 5 s pour la démo */
/* USER CODE END 3 */
