#ifndef _FMC__H
#define _FMC__H

#include <stdint.h>

/* ==================== STM32F1内部Flash操作函数声明 ==================== */

/* 写入数据到内部Flash: 以32位字为单位写入
 * 参数: saddr - 目标Flash起始地址(必须4字节对齐), wdata - 数据缓冲区, wnum - 写入字数
 * 注意: 调用前需确保目标区域已擦除 */
void ST32F1_WriteFlash(uint32_t saddr, const uint32_t *wdata, uint16_t wnum);

/* 擦除内部Flash页面: 以1KB页面为单位擦除
 * 参数: start - 起始页号, num - 连续擦除的页面数
 * 注意: 擦除后页面数据全为0xFF */
void ST32F1_EraseFlash(uint16_t start, uint16_t num);

#endif



