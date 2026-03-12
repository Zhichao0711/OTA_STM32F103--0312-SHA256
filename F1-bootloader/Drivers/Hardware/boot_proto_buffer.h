#ifndef __BOOT_PROTO_BUFFER_H__
#define __BOOT_PROTO_BUFFER_H__

#include "main.h"

/* ==================== 协议接收缓冲区大小定义 ==================== */
/* 主接收缓冲区: 用于存储从UART接收的原始数据(2KB) */
#define BOOT_PROTO_RX_BUF_SIZE   2048U
/* 子缓冲区: 用于数据分片处理(1KB) */
#define BOOT_PROTO_SUB_BUF_SIZE  1024U
/* 页面缓冲区大小: 与STM32 Flash页面大小一致(1KB) */
#define BOOT_PROTO_PAGE_BUF_SIZE ST32F1_PAGE_SIZE

/* ==================== 协议缓冲区外部声明 ==================== */
/* 全局主接收缓冲区: UART中断中填充,协议解析中消费 */
extern uint8_t g_boot_proto_rx_buf[BOOT_PROTO_RX_BUF_SIZE];
/* 全局子缓冲区: 用于临时存储拆包后的数据 */
extern uint8_t g_boot_proto_sub_buf[BOOT_PROTO_SUB_BUF_SIZE];

/* 页面缓冲区: 直接引用升级数据结构中的分页对齐缓冲区
 * 使用UpdataA结构中的UpDatabuff,确保Flash写入对齐 */
#define BOOT_PROTO_PAGE_BUF (UpdataA.UpDatabuff)

#endif



