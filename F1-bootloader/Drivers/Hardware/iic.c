#include "iic.h"

#include "driver_timer.h"

/*
 * 功能: 提供软件 I2C 时序所需的短延时。
 * 参数: 无。
 * 返回: 无。
 */
static void i2c_Delay(void)
{
    volatile uint8_t index;

    /* 通过少量空指令拉开 SCL 和 SDA 的电平变化间隔。 */
    for (index = 0U; index < 10U; index++)
    {
        __NOP();
    }
}

/*
 * 功能: 初始化软件 I2C 使用的 GPIO 引脚。
 * 参数: 无。
 * 返回: 无。
 */
void IIC_Init(void)
{
    GPIO_InitTypeDef gpio_init;

    /* 软件 I2C 使用开漏输出加上拉，空闲时保持两根线都为高电平。 */
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpio_init.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio_init.Mode = GPIO_MODE_OUTPUT_OD;
    gpio_init.Pull = GPIO_PULLUP;
    gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio_init);

    I2C_SCL_H;
    I2C_SDA_H;
}

/*
 * 功能: 产生 I2C 起始信号。
 * 参数: 无。
 * 返回: 无。
 */
void IIC_Start(void)
{
    /* 在总线空闲状态下先拉低 SDA，再拉低 SCL，构造起始条件。 */
    I2C_SDA_H;
    I2C_SCL_H;
    i2c_Delay();
    I2C_SDA_L;
    i2c_Delay();
    I2C_SCL_L;
    i2c_Delay();
}

/*
 * 功能: 产生 I2C 停止信号。
 * 参数: 无。
 * 返回: 无。
 */
void IIC_Stop(void)
{
    /* 停止条件要求 SCL 为高时释放 SDA。 */
    I2C_SDA_L;
    i2c_Delay();
    I2C_SCL_H;
    i2c_Delay();
    I2C_SDA_H;
    i2c_Delay();
}

/*
 * 功能: 在接收完一个字节后发送 ACK 应答位。
 * 参数: 无。
 * 返回: 无。
 */
void IIC_Ack(void)
{
    /* 主机拉低 SDA 并输出一个时钟脉冲，通知从机继续发送。 */
    I2C_SDA_L;
    udelay(2);
    I2C_SCL_H;
    udelay(2);
    I2C_SCL_L;
    udelay(2);
    I2C_SDA_H;
    udelay(2);
}

/*
 * 功能: 在接收最后一个字节后发送 NACK 应答位。
 * 参数: 无。
 * 返回: 无。
 */
void IIC_NAck(void)
{
    /* 主机保持 SDA 为高并输出时钟脉冲，表示本次读取结束。 */
    I2C_SDA_H;
    udelay(2);
    I2C_SCL_H;
    udelay(2);
    I2C_SCL_L;
    udelay(2);
}

/*
 * 功能: 按高位优先顺序在 SDA 线上发送一个字节。
 * 参数: txd - 函数输入参数。
 * 返回: 无。
 */
void IIC_Send_Byte(uint8_t txd)
{
    int8_t bit_index;

    /* 按高位在前的顺序依次送出 8 个数据位。 */
    for (bit_index = 7; bit_index >= 0; bit_index--)
    {
        I2C_SCL_L;
        if ((txd & BIT(bit_index)) != 0U)
        {
            I2C_SDA_H;
        }
        else
        {
            I2C_SDA_L;
        }
        /* 在 SCL 高电平期间把当前数据位提供给从机采样。 */
        udelay(2);
        I2C_SCL_H;
        udelay(2);
    }

    /* 发送完成后释放 SDA，准备接收从机 ACK。 */
    I2C_SCL_L;
    I2C_SDA_H;
}

/*
 * 功能: 等待从设备对上一个字节返回 ACK。
 * 参数: timeout - 超时计数值。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 超时后会拉低时钟线，避免总线悬挂。
 */
uint8_t IIC_Wait_Ack(int16_t timeout)
{
    /* 主机释放 SDA，由从机在应答位阶段主动拉低。 */
    I2C_SDA_H;
    do
    {
        timeout--;
        udelay(2);
    } while ((READ_SDA != GPIO_PIN_RESET) && (timeout >= 0));

    if (timeout < 0)
    {
        /* 超时说明从机未应答，主动拉低时钟结束本轮等待。 */
        I2C_SCL_L;
        return 1U;
    }

    /* 在 SCL 高电平期间再次确认 ACK 电平，贴近标准 I2C 采样时序。 */
    I2C_SCL_H;
    udelay(2);
    if (READ_SDA != GPIO_PIN_RESET)
    {
        I2C_SCL_L;
        return 2U;
    }

    I2C_SCL_L;
    udelay(2);
    return 0U;
}

/*
 * 功能: 从 SDA 线上按高位优先接收一个字节。
 * 参数: ack - 函数输入参数。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 接收结束后会根据 ack 参数发送 ACK 或 NACK。
 */
uint8_t IIC_Rev_Byte(uint8_t ack)
{
    int8_t bit_index;
    uint8_t rxd;

    rxd = 0U;
    /* 读数据时主机必须先释放 SDA，让从机驱动数据线。 */
    I2C_SDA_H;

    for (bit_index = 7; bit_index >= 0; bit_index--)
    {
        I2C_SCL_L;
        udelay(2);
        I2C_SCL_H;
        /* 在时钟高电平期间采样当前位，并按 MSB 顺序写入结果。 */
        udelay(2);
        if (READ_SDA == GPIO_PIN_SET)
        {
            rxd |= BIT(bit_index);
        }
        udelay(2);
    }

    I2C_SCL_L;
    udelay(2);

    /* 根据调用方要求返回 ACK 或 NACK，控制后续是否继续读。 */
    if (ack != 0U)
    {
        IIC_Ack();
    }
    else
    {
        IIC_NAck();
    }

    return rxd;
}

/*
 * 功能: 探测指定 I2C 地址的设备是否存在。
 * 参数: address - 线性地址或 24 位地址值。
 * 返回: 8 位状态值或布尔结果。
 */
uint8_t i2c_CheckDevice(uint8_t address)
{
    uint8_t ack_status;

    /* 发送从机地址并根据应答结果判断设备是否存在。 */
    IIC_Init();
    IIC_Start();
    IIC_Send_Byte(address);
    ack_status = IIC_Wait_Ack(100);
    IIC_Stop();

    return ack_status;
}
