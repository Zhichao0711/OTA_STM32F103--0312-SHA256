#ifndef __BOOT_ZMODEM_H__
#define __BOOT_ZMODEM_H__

#include "stdint.h"

typedef enum
{
    BOOT_ZMODEM_TARGET_APP_A = 0U,
    BOOT_ZMODEM_TARGET_W25Q64 = 1U
} BootZModemTarget;

typedef struct
{
    BootZModemTarget target;
    uint8_t block_num;
} BootZModemConfig;

void BootZModem_Reset(void);
void BootZModem_Start(const BootZModemConfig *config);
void BootZModem_ProcessBytes(const uint8_t *data, uint16_t len);
void BootZModem_Poll(void);
uint8_t BootZModem_IsActive(void);
uint8_t BootZModem_TakeCompletionFlag(void);

#endif
