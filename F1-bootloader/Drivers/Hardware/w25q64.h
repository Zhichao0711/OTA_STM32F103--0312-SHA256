#ifndef __W25Q64_H
#define __W25Q64_H
#include "stdint.h"
#include "stm32f1xx_hal.h"

#define TIMEOUT	500
#define CS_ENABLE       HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_RESET)
#define CS_DISABLE      HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9, GPIO_PIN_SET)

uint8_t SPI1_ReadWriteByte(uint8_t txd);
void SPI_Write(uint8_t *wdata,uint16_t len);
void SPI_Read(uint8_t *rdata,uint16_t len);
void W25Q64_Init(void);
void W25Q64_WaitBusy(void);
void W25Q64_Enable(void);
void W25Q64_Erase_64K(uint8_t blkNum);
void W25Q64_Erase64K(uint8_t blkNum);
void W25Q64_PageWrite(uint8_t *wbuff,uint16_t pageNum);
void W25Q64_Read(uint8_t *rbuff,uint32_t addr,uint16_t len);
void SPI_LoopbackTest(void);
void W25Q64_Test(void);
#endif

