#ifndef __W25Q64_H
#define __W25Q64_H

#include <stdint.h>

#include "stm32f1xx_hal.h"

#define TIMEOUT 500U
#define CS_ENABLE  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_RESET)
#define CS_DISABLE HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_SET)

/* Initialize the chip-select line and SPI peripheral used by W25Q64. */
void W25Q64_Init(void);

/* Erase one 64 KiB block selected by block number. */
void W25Q64_Erase64K(uint8_t block_num);

/* Program one 256-byte flash page. */
void W25Q64_PageWrite(const uint8_t *write_buffer, uint16_t page_num);

/* Read an arbitrary number of bytes starting from a 24-bit address. */
void W25Q64_Read(uint8_t *read_buffer, uint32_t address, uint16_t len);

#endif
