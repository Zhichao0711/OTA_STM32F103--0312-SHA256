#ifndef BOOT_CRC_H
#define BOOT_CRC_H

#include <stdint.h>

#define BOOT_CRC16_CCITT_INIT 0x0000U
#define BOOT_CRC32_INIT 0xFFFFFFFFUL

/* Update one CRC16-CCITT accumulator with a single byte. */
uint16_t BootCrc16CcittUpdate(uint16_t crc, uint8_t data);

/* Calculate CRC16-CCITT for the supplied byte range. */
uint16_t BootCrc16CcittCompute(const uint8_t *data, uint16_t len);

/* Update one reflected CRC32 accumulator with a single byte. */
uint32_t BootCrc32Update(uint32_t crc, uint8_t data);

/* Finalize a reflected CRC32 accumulator. */
uint32_t BootCrc32Finalize(uint32_t crc);

/* Calculate CRC32 for the supplied byte range. */
uint32_t BootCrc32Compute(const uint8_t *data, uint16_t len);

#endif
