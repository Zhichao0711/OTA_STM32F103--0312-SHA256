#include "iic.h"

#include "driver_timer.h"

/* Keep the SCL high and low phases close to the original software timing. */
static void i2c_Delay(void)
{
    volatile uint8_t index;

    for (index = 0U; index < 10U; index++)
    {
        __NOP();
    }
}

/* Configure PB6/PB7 as open-drain GPIO pins for bit-banged I2C. */
void IIC_Init(void)
{
    GPIO_InitTypeDef gpio_init;

    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpio_init.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio_init.Mode = GPIO_MODE_OUTPUT_OD;
    gpio_init.Pull = GPIO_PULLUP;
    gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio_init);

    I2C_SCL_H;
    I2C_SDA_H;
}

/* Generate the I2C START condition. */
void IIC_Start(void)
{
    I2C_SDA_H;
    I2C_SCL_H;
    i2c_Delay();
    I2C_SDA_L;
    i2c_Delay();
    I2C_SCL_L;
    i2c_Delay();
}

/* Generate the I2C STOP condition. */
void IIC_Stop(void)
{
    I2C_SDA_L;
    i2c_Delay();
    I2C_SCL_H;
    i2c_Delay();
    I2C_SDA_H;
    i2c_Delay();
}

/* Send an ACK bit after receiving a byte. */
void IIC_Ack(void)
{
    I2C_SDA_L;
    udelay(2);
    I2C_SCL_H;
    udelay(2);
    I2C_SCL_L;
    udelay(2);
    I2C_SDA_H;
    udelay(2);
}

/* Send a NACK bit after receiving the final byte. */
void IIC_NAck(void)
{
    I2C_SDA_H;
    udelay(2);
    I2C_SCL_H;
    udelay(2);
    I2C_SCL_L;
    udelay(2);
}

/* Shift one byte out on SDA, most-significant bit first. */
void IIC_Send_Byte(uint8_t txd)
{
    int8_t bit_index;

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
        udelay(2);
        I2C_SCL_H;
        udelay(2);
    }

    I2C_SCL_L;
    I2C_SDA_H;
}

/* Wait for the target device to acknowledge the previously sent byte. */
uint8_t IIC_Wait_Ack(int16_t timeout)
{
    I2C_SDA_H;
    do
    {
        timeout--;
        udelay(2);
    } while ((READ_SDA != GPIO_PIN_RESET) && (timeout >= 0));

    if (timeout < 0)
    {
        I2C_SCL_L;
        return 1U;
    }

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

/* Shift one byte in and end the transfer with ACK or NACK. */
uint8_t IIC_Rev_Byte(uint8_t ack)
{
    int8_t bit_index;
    uint8_t rxd;

    rxd = 0U;
    I2C_SDA_H;

    for (bit_index = 7; bit_index >= 0; bit_index--)
    {
        I2C_SCL_L;
        udelay(2);
        I2C_SCL_H;
        udelay(2);
        if (READ_SDA == GPIO_PIN_SET)
        {
            rxd |= BIT(bit_index);
        }
        udelay(2);
    }

    I2C_SCL_L;
    udelay(2);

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

/* Probe whether a device responds to the supplied write address. */
uint8_t i2c_CheckDevice(uint8_t address)
{
    uint8_t ack_status;

    IIC_Init();
    IIC_Start();
    IIC_Send_Byte(address);
    ack_status = IIC_Wait_Ack(100);
    IIC_Stop();

    return ack_status;
}
