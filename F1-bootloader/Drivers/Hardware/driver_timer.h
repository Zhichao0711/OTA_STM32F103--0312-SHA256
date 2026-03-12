#ifndef _DRIVER_TIMER_H
#define _DRIVER_TIMER_H

#include <stdint.h>

/* Busy-wait for the requested number of microseconds. */
void udelay(int us);

/* Busy-wait for the requested number of milliseconds. */
void mdelay(int ms);

/* Return the current uptime in nanoseconds derived from TIM4 and HAL tick. */
uint64_t system_get_ns(void);

#endif
