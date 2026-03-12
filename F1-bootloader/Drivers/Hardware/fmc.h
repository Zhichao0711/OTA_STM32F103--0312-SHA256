#ifndef _FMC__H
#define _FMC__H

#include <stdint.h>

/* Program aligned 32-bit words into the internal STM32 flash. */
void ST32F1_WriteFlash(uint32_t saddr, const uint32_t *wdata, uint16_t wnum);

/* Erase one or more 1 KiB flash pages starting at the supplied page index. */
void ST32F1_EraseFlash(uint16_t start, uint16_t num);

#endif
