#ifndef __AT24C02_H
#define __AT24C02_H

#include <stdint.h>
#include <string.h>

#include "stm32f1xx_hal.h"

/* ==================== AT24C02 I2C地址定义 ==================== */
/* AT24C02 I2C写地址: 1010(A2)(A1)(A0)0 = 0xA0, A2/A1/A0均接地 */
#define AT24C02_WADDR 0xA0U
/* AT24C02 I2C读地址: 1010(A2)(A1)(A0)1 = 0xA1 */
#define AT24C02_RADDR 0xA1U

/* Write one byte to the specified EEPROM address. */
uint8_t AT24C02_WriteByte(uint8_t addr, uint8_t wdata);

/* Write one full 16-byte EEPROM page. */
uint8_t AT24C02_WritePage(uint8_t addr, const uint8_t *wdata);

/* Read a byte range from EEPROM starting at the specified address. */
uint8_t AT24C02_ReadData(uint8_t addr, uint8_t *rdata, uint16_t len);

/* Read a single byte from EEPROM. */
uint8_t AT24C02_ReadByte(uint8_t addr);

/* Load persisted OTA metadata from EEPROM into RAM. */
void AT24C02_ReadOTAInfo(void);

/* Persist the current OTA metadata structure to EEPROM. */
void AT24C02_WriteOTAInfo(void);

/* Probe the EEPROM over software I2C. */
uint8_t ee_CheckOk(void);

#endif




