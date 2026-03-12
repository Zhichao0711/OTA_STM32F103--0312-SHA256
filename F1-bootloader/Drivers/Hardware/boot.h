#ifndef __BOOT_H
#define __BOOT_H

#include <stdint.h>

/* ==================== Bootloader主函数声明 ==================== */

/* 引导程序入口: 决定进入Boot菜单还是跳转到APP A区执行
 * 检查OTA标志位,如需升级则进入Boot模式,否则直接跳转到应用程序 */
void BootLoader_Brance(void);

/* 初始化Bootloader: 重置命令和协议状态机,准备接收升级命令
 * 包括初始化外设、清除状态标志等 */
void BootLoader_Init(void);

/* 处理UART接收的数据帧: 根据当前协议状态分发到对应的协议处理器
 * 参数: data - 接收数据指针, len - 数据长度
 * 支持XModem/YModem/ZModem等多种升级协议 */
void BootLoader_ProcessFrame(uint8_t *data, uint16_t len);

/* Bootloader后台任务: 在主循环中周期性调用
 * 处理各协议的轮询任务、超时检测、状态更新等 */
void BootLoader_BackgroundTask(void);

#endif





