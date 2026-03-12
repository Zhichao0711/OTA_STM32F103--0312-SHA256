#ifndef BOOT_XMODEM_H
#define BOOT_XMODEM_H

#include <stdint.h>

void BootXModem_Reset(void);
void BootXModem_Poll(void);
void BootXModem_ProcessFrame(const uint8_t *data, uint16_t len);

#endif
