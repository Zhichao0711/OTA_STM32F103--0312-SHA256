#ifndef _FMC__H
#define _FMC__H

#include <stdint.h>

void ST32F1_WriteFlash(uint32_t saddr, uint32_t *wdata, uint16_t wnum);
void ST32F1_EraseFlash(uint16_t start, uint16_t num);
void Flash_EAW_Test(void);

#endif
