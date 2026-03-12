#ifndef __BOOT_H
#define __BOOT_H
#include "stdint.h"

typedef void (*load_a)(void);
void BootLoader_Brance(void);
void BootLoader_Init(void);
void BootLoader_ProcessFrame(uint8_t *data, uint16_t len);
void BootLoader_BackgroundTask(void);
void MSR_SP(uint32_t addr);
void LOAD_A(uint32_t addr);
void Bootloader_Clear(void);
uint8_t BootLoader_Enter(uint8_t timeout);
void BootLoader_Info(void);
void BootLoader_Event(uint8_t *data,uint16_t len);
uint16_t Xmodem_CRC16(uint8_t *data,uint16_t len);
#endif




