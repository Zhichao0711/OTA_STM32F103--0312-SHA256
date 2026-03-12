#ifndef BOOT_CRC_H
#define BOOT_CRC_H

#include <stdint.h>

#define BOOT_CRC16_CCITT_INIT 0x0000U
#define BOOT_CRC32_INIT       0xFFFFFFFFUL

uint16_t BootCrc16CcittUpdate(uint16_t crc, uint8_t data);
uint16_t BootCrc16CcittCompute(const uint8_t *data, uint16_t len);

uint32_t BootCrc32Update(uint32_t crc, uint8_t data);
uint32_t BootCrc32Finalize(uint32_t crc);
uint32_t BootCrc32Compute(const uint8_t *data, uint16_t len);

#endif
