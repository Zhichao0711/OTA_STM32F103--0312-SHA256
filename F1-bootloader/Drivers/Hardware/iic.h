#ifndef __IIC_H__
#define __IIC_H__

#include <stdint.h>

#include "stm32f1xx_hal.h"

#define BIT(x) (1U << (x))

#define I2C_SCL_H HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET)
#define I2C_SCL_L HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET)

#define I2C_SDA_H HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_SET)
#define I2C_SDA_L HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_RESET)

#define READ_SDA HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7)

/* Initialize the GPIO pins used by the bit-banged I2C bus. */
void IIC_Init(void);

/* Drive an I2C START condition. */
void IIC_Start(void);

/* Drive an I2C STOP condition. */
void IIC_Stop(void);

/* Drive an I2C NACK bit. */
void IIC_NAck(void);

/* Drive an I2C ACK bit. */
void IIC_Ack(void);

/* Shift one byte out on the software I2C bus. */
void IIC_Send_Byte(uint8_t txd);

/* Wait for the target device to pull SDA low during the ACK cycle. */
uint8_t IIC_Wait_Ack(int16_t timeout);

/* Shift one byte in and send ACK or NACK afterwards. */
uint8_t IIC_Rev_Byte(uint8_t ack);

/* Probe one device address on the software I2C bus. */
uint8_t i2c_CheckDevice(uint8_t address);

#endif
