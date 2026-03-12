#include "driver_timer.h"

#include "stm32f1xx_hal.h"

extern TIM_HandleTypeDef htim4;

/* Busy-wait in microseconds using the 1 MHz TIM4 time base configured by HAL. */
void udelay(int us)
{
    uint32_t ticks;
    uint32_t start;
    uint32_t now;
    uint32_t elapsed;
    uint32_t reload;

    if (us <= 0)
    {
        return;
    }

    reload = __HAL_TIM_GET_AUTORELOAD(&htim4) + 1U;
    ticks = (uint32_t)us;
    start = __HAL_TIM_GET_COUNTER(&htim4);
    elapsed = 0U;

    while (elapsed < ticks)
    {
        now = __HAL_TIM_GET_COUNTER(&htim4);
        if (now >= start)
        {
            elapsed += now - start;
        }
        else
        {
            elapsed += reload - start + now;
        }
        start = now;
    }
}

/* Build a millisecond delay from the microsecond helper to keep one timing path. */
void mdelay(int ms)
{
    int index;

    for (index = 0; index < ms; index++)
    {
        udelay(1000);
    }
}

/* Combine the millisecond HAL tick and current TIM4 counter into one timestamp. */
uint64_t system_get_ns(void)
{
    uint64_t ns;
    uint64_t counter;
    uint64_t reload;

    reload = (uint64_t)__HAL_TIM_GET_AUTORELOAD(&htim4) + 1ULL;
    counter = __HAL_TIM_GET_COUNTER(&htim4);

    ns = (uint64_t)HAL_GetTick() * 1000000ULL;
    ns += counter * 1000000ULL / reload;
    return ns;
}
