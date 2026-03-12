#ifndef __BOOT_YMODEM_H__
#define __BOOT_YMODEM_H__

#include "stdint.h"

typedef enum
{
    BOOT_YMODEM_TARGET_APP_A = 0U,
    BOOT_YMODEM_TARGET_W25Q64 = 1U
} BootYModemTarget;

typedef struct
{
    BootYModemTarget target;
    uint8_t block_num;
} BootYModemConfig;

void BootYModem_Reset(void);
void BootYModem_Start(const BootYModemConfig *config);
void BootYModem_ProcessBytes(const uint8_t *data, uint16_t len);
void BootYModem_Poll(void);
uint8_t BootYModem_IsActive(void);
uint8_t BootYModem_TakeCompletionFlag(void);

#endif
