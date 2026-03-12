#include "driver_timer.h"

#include "stm32f1xx_hal.h"

extern TIM_HandleTypeDef htim4;

/*
 * 功能: 使用 TIM4 当前计数值实现微秒级忙等待延时。
 * 参数: us - 函数输入参数。
 * 返回: 无。
 * 说明: 依赖系统已经把 TIM4 配置为 1 MHz 计数基准。
 */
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

    /* 读取自动重装值，用于处理 TIM4 计数器回绕场景。 */
    reload = __HAL_TIM_GET_AUTORELOAD(&htim4) + 1U;
    ticks = (uint32_t)us;
    start = __HAL_TIM_GET_COUNTER(&htim4);
    elapsed = 0U;

    while (elapsed < ticks)
    {
        now = __HAL_TIM_GET_COUNTER(&htim4);
        if (now >= start)
        {
            /* 计数器正常递增时，直接累加本轮经过的 tick 数。 */
            elapsed += now - start;
        }
        else
        {
            /* 计数器回绕时，把回绕前后的时间一起折算进累计值。 */
            elapsed += reload - start + now;
        }
        start = now;
    }
}

/*
 * 功能: 在微秒延时基础上实现毫秒级忙等待延时。
 * 参数: ms - 函数输入参数。
 * 返回: 无。
 */
void mdelay(int ms)
{
    int index;

    /* 毫秒延时复用微秒延时，避免依赖额外的系统定时器。 */
    for (index = 0; index < ms; index++)
    {
        udelay(1000);
    }
}

/*
 * 功能: 根据 TIM4 计数值换算当前系统纳秒时间戳。
 * 参数: 无。
 * 返回: 与函数签名对应的结果值。
 */
uint64_t system_get_ns(void)
{
    uint64_t ns;
    uint64_t counter;
    uint64_t reload;

    /* SysTick 提供毫秒级基准，TIM4 当前计数补足毫秒内的细分时间。 */
    reload = (uint64_t)__HAL_TIM_GET_AUTORELOAD(&htim4) + 1ULL;
    counter = __HAL_TIM_GET_COUNTER(&htim4);

    ns = (uint64_t)HAL_GetTick() * 1000000ULL;
    ns += counter * 1000000ULL / reload;
    return ns;
}
