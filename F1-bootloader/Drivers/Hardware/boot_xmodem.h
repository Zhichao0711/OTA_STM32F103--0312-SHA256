#ifndef BOOT_XMODEM_H
#define BOOT_XMODEM_H

#include <stdint.h>

/* ==================== XModem协议函数声明 ==================== */

/* 重置XModem传输状态: 清除所有计数器和状态标志,准备重新接收 */
void BootXModem_Reset(void);

/* XModem轮询处理: 在主循环中调用,处理超时和协议状态机
 * 负责检测接收超时、维护传输计时器、更新进度状态 */
void BootXModem_Poll(void);

/* 处理接收到的UART数据帧: 解析XModem协议数据
 * 参数: data - 接收数据指针, len - 数据长度 */
void BootXModem_ProcessFrame(const uint8_t *data, uint16_t len);

/* 用户主动中止XModem传输: 清除状态并返回菜单 */
void BootXModem_Abort(void);

#endif
