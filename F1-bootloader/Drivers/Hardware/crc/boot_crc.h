#ifndef BOOT_CRC_H
#define BOOT_CRC_H

#include <stdint.h>

/* ==================== CRC算法初始值定义 ==================== */
/* CRC16-CCITT初始值: XModem协议标准初始值 */
#define BOOT_CRC16_CCITT_INIT 0x0000U
/* CRC32初始值: 标准CRC32多项式的初始值(全1) */
#define BOOT_CRC32_INIT 0xFFFFFFFFUL

/* ==================== CRC16-CCITT函数声明 ==================== */

/* 更新CRC16-CCITT累加器: 将单字节数据加入当前CRC计算
 * 参数: crc - 当前CRC值, data - 新增数据字节
 * 返回: 更新后的CRC值 */
uint16_t BootCrc16CcittUpdate(uint16_t crc, uint8_t data);

/* 计算数据缓冲区的CRC16-CCITT值
 * 参数: data - 数据缓冲区指针, len - 数据长度
 * 返回: 16位CRC校验值 */
uint16_t BootCrc16CcittCompute(const uint8_t *data, uint16_t len);

/* ==================== CRC32函数声明 ==================== */

/* 更新CRC32累加器(反射算法): 将单字节数据加入当前CRC计算
 * 参数: crc - 当前CRC值, data - 新增数据字节
 * 返回: 更新后的CRC值 */
uint32_t BootCrc32Update(uint32_t crc, uint8_t data);

/* 完成CRC32计算: 对最终的CRC值进行反射处理
 * 参数: crc - 最终CRC累加值
 * 返回: 处理后的CRC32值 */
uint32_t BootCrc32Finalize(uint32_t crc);

/* 计算数据缓冲区的CRC32值
 * 参数: data - 数据缓冲区指针, len - 数据长度
 * 返回: 32位CRC校验值 */
uint32_t BootCrc32Compute(const uint8_t *data, uint16_t len);


#endif





