#ifndef __IIC_H__
#define __IIC_H__

#define BIT(x) (1U << (x))

#define I2C_SCL_H     HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6,GPIO_PIN_SET)			     /* SCL = 1 */
#define I2C_SCL_L     HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6,GPIO_PIN_RESET)			 /* SCL = 0 */

#define I2C_SDA_H     HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7,GPIO_PIN_SET)				 /* SDA = 1 */
#define I2C_SDA_L     HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7,GPIO_PIN_RESET)			 /* SDA = 0 */

#define READ_SDA      HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7)   

void IIC_Init(void);
void IIC_Start(void);
void IIC_Stop(void);
void IIC_NAck(void);
void IIC_Ack(void);
void IIC_Send_Byte(uint8_t txd);
uint8_t IIC_Wait_Ack(int16_t timeout);
uint8_t IIC_Rev_Byte(uint8_t ack);
uint8_t i2c_CheckDevice(uint8_t _Address);



#endif  







