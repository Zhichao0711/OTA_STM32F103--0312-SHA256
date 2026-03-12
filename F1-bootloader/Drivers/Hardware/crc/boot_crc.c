#include "boot_crc.h"

#define BOOT_CRC16_CCITT_POLY 0x1021U
#define BOOT_CRC32_POLY 0xEDB88320UL

/* Fold one byte into an MSB-first CRC16-CCITT accumulator. */
uint16_t BootCrc16CcittUpdate(uint16_t crc, uint8_t data)
{
    uint8_t bit;

    crc ^= (uint16_t)((uint16_t)data << 8);
    for (bit = 0U; bit < 8U; bit++)
    {
        if ((crc & 0x8000U) != 0U)
        {
            crc = (uint16_t)((crc << 1) ^ BOOT_CRC16_CCITT_POLY);
        }
        else
        {
            crc = (uint16_t)(crc << 1);
        }
    }

    return crc;
}

/* Calculate CRC16-CCITT over a byte buffer. */
uint16_t BootCrc16CcittCompute(const uint8_t *data, uint16_t len)
{
    uint16_t crc;
    uint16_t index;

    crc = BOOT_CRC16_CCITT_INIT;
    for (index = 0U; index < len; index++)
    {
        crc = BootCrc16CcittUpdate(crc, data[index]);
    }

    return crc;
}

/* Fold one byte into a reflected CRC32 accumulator. */
uint32_t BootCrc32Update(uint32_t crc, uint8_t data)
{
    uint8_t bit;

    crc ^= (uint32_t)data;
    for (bit = 0U; bit < 8U; bit++)
    {
        if ((crc & 1UL) != 0UL)
        {
            crc = (crc >> 1) ^ BOOT_CRC32_POLY;
        }
        else
        {
            crc >>= 1;
        }
    }

    return crc;
}

/* Finalize a reflected CRC32 accumulator by applying the output xor. */
uint32_t BootCrc32Finalize(uint32_t crc)
{
    return ~crc;
}

/* Calculate reflected CRC32 over a byte buffer. */
uint32_t BootCrc32Compute(const uint8_t *data, uint16_t len)
{
    uint32_t crc;
    uint16_t index;

    crc = BOOT_CRC32_INIT;
    for (index = 0U; index < len; index++)
    {
        crc = BootCrc32Update(crc, data[index]);
    }

    return BootCrc32Finalize(crc);
}
