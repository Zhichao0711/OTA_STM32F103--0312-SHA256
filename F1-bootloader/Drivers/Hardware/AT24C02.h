#ifndef __AT240C2_H
#define __AT240C2_H
#include "stm32f1xx_hal.h"
#include "stdint.h"
#include "string.h"

#define AT24C02_WADDR 0xA0
#define AT24C02_RADDR 0XA1  



uint8_t AT24C02_WriteByte(uint8_t addr,uint8_t wdata);
uint8_t AT24C02_WritePage(uint8_t addr,uint8_t *wdata);
uint8_t AT24C02_ReadData(uint8_t addr,uint8_t *rdata,uint16_t len);
uint8_t AT24C02_ReadByte(uint8_t addr);
void AT24C02_ReadOTAInfo(void);
void AT24C02_WriteOTAInfo(void);
uint8_t ee_CheckOk(void);
void AT24C02_Test(void);
#endif




