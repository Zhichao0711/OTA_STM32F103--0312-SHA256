#ifndef __BOOT_YMODEM_H__
#define __BOOT_YMODEM_H__

#include "stdint.h"

/* ==================== YModem升级目标设备枚举 ==================== */
typedef enum
{
    BOOT_YMODEM_TARGET_APP_A = 0U,    /* 目标为内部Flash A区: 升级STM32内部Flash应用程序 */
    BOOT_YMODEM_TARGET_W25Q64 = 1U   /* 目标为外部W25Q64 Flash: 升级外部SPI Flash存储的固件 */
} BootYModemTarget;

/* ==================== YModem传输配置结构体 ==================== */
typedef struct
{
    BootYModemTarget target;    /* 升级目标设备选择 */
    uint8_t block_num;          /* 当前传输的块号(从1开始) */
} BootYModemConfig;

/* ==================== YModem协议函数声明 ==================== */

/* 重置YModem传输状态: 清除所有计数器和状态标志 */
void BootYModem_Reset(void);

/* 启动YModem传输: 根据配置参数开始接收文件
 * 参数: config - 包含目标和初始块号配置 */
void BootYModem_Start(const BootYModemConfig *config);

/* 处理接收到的数据字节: 解析YModem协议数据帧
 * 参数: data - 接收数据缓冲区, len - 数据长度 */
void BootYModem_ProcessBytes(const uint8_t *data, uint16_t len);

/* YModem后台处理: 在主循环中调用,处理超时和协议状态机 */
void BootYModem_Poll(void);

/* 查询YModem是否处于活动状态: 判断是否有传输正在进行
 * 返回: 1-传输中, 0-空闲 */
uint8_t BootYModem_IsActive(void);

/* 获取传输完成标志: 原子获取并清除完成标志
 * 返回: 1-传输完成, 0-未完成 */
uint8_t BootYModem_TakeCompletionFlag(void);

/* 用户主动中止YModem传输: 回送取消字符并返回菜单 */
void BootYModem_Abort(void);

#endif
