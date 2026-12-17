/* Bouchon HAL minimal pour compiler et tester sur PC (pas utilisé sur la carte). */
#ifndef MAIN_H_STUB
#define MAIN_H_STUB
#include <stdint.h>
#include <stddef.h>
typedef enum { HAL_OK = 0, HAL_ERROR, HAL_BUSY, HAL_TIMEOUT } HAL_StatusTypeDef;
typedef struct { int dummy; } I2C_HandleTypeDef;
#define I2C_MEMADD_SIZE_8BIT 1u
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef*, uint16_t, uint16_t, uint16_t, uint8_t*, uint16_t, uint32_t);
HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef*, uint16_t, uint16_t, uint16_t, uint8_t*, uint16_t, uint32_t);
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t);
static inline void __disable_irq(void){}
static inline void __enable_irq(void){}
#endif
