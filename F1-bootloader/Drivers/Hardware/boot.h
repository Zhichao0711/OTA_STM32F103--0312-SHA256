#ifndef __BOOT_H
#define __BOOT_H

#include <stdint.h>

/* Decide whether to enter the boot menu or jump to APP A. */
void BootLoader_Brance(void);

/* Reset the bootloader command and protocol state machines. */
void BootLoader_Init(void);

/* Dispatch one received UART frame into the active bootloader state. */
void BootLoader_ProcessFrame(uint8_t *data, uint16_t len);

/* Run background polling hooks for active transfer protocols. */
void BootLoader_BackgroundTask(void);

#endif




