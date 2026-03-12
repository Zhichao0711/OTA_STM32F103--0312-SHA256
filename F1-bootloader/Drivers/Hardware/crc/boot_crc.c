#include "boot_crc.h"

#define BOOT_CRC16_CCITT_POLY 	0x1021U
#define BOOT_CRC32_POLY 		0xEDB88320UL

/*
 * 功能: 将一个字节按 MSB 优先方式并入 CRC16-CCITT 累加器。
 * 参数: crc - 当前 CRC 累加值。
 *       data - 输入的数据或待解析的数据缓冲区。
 * 返回: 更新后的 CRC16-CCITT 结果。
 * 说明: 多项式使用 0x1021，初始值由调用方传入，适用于本工程的 XMODEM 和 ZMODEM 校验流程。
 */
uint16_t BootCrc16CcittUpdate(uint16_t crc, uint8_t data)
{
    uint8_t bit;

    /* 将输入字节对齐到 CRC 高 8 位，按 MSB 优先规则并入本轮计算。 */
    crc ^= (uint16_t)((uint16_t)data << 8);
    for (bit = 0U; bit < 8U; bit++)
    {
        /* 逐位左移并判断最高位是否需要补偿生成多项式。 */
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

/*
 * 功能: 计算一段缓冲区的 CRC16-CCITT 校验值。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 整段数据的 CRC16-CCITT 结果。
 * 说明: 函数会从工程定义的初始值开始，逐字节调用 BootCrc16CcittUpdate 完成累加。
 */
uint16_t BootCrc16CcittCompute(const uint8_t *data, uint16_t len)
{
    uint16_t crc;
    uint16_t index;

    /* 先装载协议约定的初始值，再逐字节调用单步更新函数。 */
    crc = BOOT_CRC16_CCITT_INIT;
    for (index = 0U; index < len; index++)
    {
        crc = BootCrc16CcittUpdate(crc, data[index]);
    }

    return crc;
}

/*
 * 功能: 将一个字节并入反射型 CRC32 累加器。
 * 参数: crc - 当前 CRC 累加值。
 *       data - 输入的数据或待解析的数据缓冲区。
 * 返回: 更新后的 CRC32 累加值。
 * 说明: 按低位优先方式移位，使用 0xEDB88320 作为反射多项式。
 */
uint32_t BootCrc32Update(uint32_t crc, uint8_t data)
{
    uint8_t bit;

    /* CRC32 采用反射算法，因此先把新字节并入低 8 位。 */
    crc ^= (uint32_t)data;
    for (bit = 0U; bit < 8U; bit++)
    {
        /* 逐位右移，当最低位为 1 时补上反射多项式。 */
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

/*
 * 功能: 对 CRC32 累加值执行最终异或收尾。
 * 参数: crc - 当前 CRC 累加值。
 * 返回: 完成输出异或后的 CRC32 结果。
 */
uint32_t BootCrc32Finalize(uint32_t crc)
{
    return ~crc;
}

/*
 * 功能: 计算一段缓冲区的反射型 CRC32 校验值。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 整段数据的 CRC32 结果。
 * 说明: 函数会从 0xFFFFFFFF 初始值开始累加，并在结束时执行输出异或。
 */
uint32_t BootCrc32Compute(const uint8_t *data, uint16_t len)
{
    uint32_t crc;
    uint16_t index;

    /* 以全 1 初值开始累加，结束时再做统一反码收尾。 */
    crc = BOOT_CRC32_INIT;
    for (index = 0U; index < len; index++)
    {
        crc = BootCrc32Update(crc, data[index]);
    }

    return BootCrc32Finalize(crc);
}
