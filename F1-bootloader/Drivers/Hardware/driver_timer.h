#ifndef _DRIVER_TIMER_H
#define _DRIVER_TIMER_H

#include <stdint.h>

/* ==================== 延时函数声明 ==================== */

/* 微秒级延时: 使用TIM4定时器实现精确微秒延时
 * 参数: us - 延时微秒数 */
void udelay(int us);

/* 毫秒级延时: 基于udelay实现毫秒延时
 * 参数: ms - 延时毫秒数 */
void mdelay(int ms);

/* 获取系统时间(纳秒): 基于TIM4计数器和HAL_tick计算
 * 返回: 系统运行以来的总纳秒数(64位,可避免溢出) */
uint64_t system_get_ns(void);

#endif









