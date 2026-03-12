#ifndef __IIC_H__
#define __IIC_H__

#include <stdint.h>

#include "stm32f1xx_hal.h"

/* ==================== 软件I2C位操作宏 ==================== */
/* 位操作辅助宏: 将指定位号转换为对应的位掩码 */
#define BIT(x) (1U << (x))

/* ==================== I2C GPIO引脚定义 ==================== */
/* I2C时钟线(SCL) - PB6: 软件模拟I2C的时钟信号输出 */
#define I2C_SCL_H HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET)
#define I2C_SCL_L HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET)

/* I2C数据线(SDA) - PB7: 软件模拟I2C的数据信号输入输出 */
#define I2C_SDA_H HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_SET)
#define I2C_SDA_L HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_RESET)

/* 读取SDA引脚状态: 用于检测从设备的应答信号 */
#define READ_SDA HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7)

/* ==================== 软件I2C函数声明 ==================== */

/* 初始化软件I2C: 配置GPIO引脚为开漏输出模式 */
void IIC_Init(void);

/* 发送I2C起始信号: SCL为高电平时,SDA从高变低表示起始条件 */
void IIC_Start(void);

/* 发送I2C停止信号: SCL为高电平时,SDA从低变高表示停止条件 */
void IIC_Stop(void);

/* 发送I2C非应答(NACK)信号: SDA保持高电平表示不应答 */
void IIC_NAck(void);

/* 发送I2C应答(ACK)信号: SDA拉低表示应答 */
void IIC_Ack(void);

/* 发送一个字节数据: 高位先出,每发送一位SCL产生一个脉冲 */
void IIC_Send_Byte(uint8_t txd);

/* 等待从设备应答: 检测SDA是否被从设备拉低,超时返回错误 */
uint8_t IIC_Wait_Ack(int16_t timeout);

/* 接收一个字节数据: 接收后发送ACK(ack=0)或NACK(ack=1) */
uint8_t IIC_Rev_Byte(uint8_t ack);

/* 检测I2C设备: 向指定地址发送开始信号,检测是否有设备响应 */
uint8_t i2c_CheckDevice(uint8_t address);

#endif

