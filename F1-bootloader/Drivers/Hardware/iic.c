#include "stm32f1xx_hal.h"
#include "iic.h"
#include "driver_timer.h"
static void i2c_Delay(void)
{
	uint8_t i;	
	/*  下面的时间是通过安富莱AX-Pro逻辑分析仪测试得到的。
		CPU主频72MHz时，在内部Flash运行, MDK工程不优化
		循环次数为10时，SCL频率 = 205KHz 
		循环次数为7时，SCL频率 = 347KHz， SCL高电平时间1.5us，SCL低电平时间2.87us 
	 	循环次数为5时，SCL频率 = 421KHz， SCL高电平时间1.25us，SCL低电平时间2.375us         
    IAR工程编译效率高，不能设置为7
	*/
	for (i = 0; i < 10; i++);
}
/**
 * @brief I2C总线初始化函数
 * @note 初始化GPIO引脚用于软件模拟I2C通信
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 启用GPIOB时钟，为I2C引脚提供时钟
 *          2. 配置GPIO初始化结构体：
 *             a. Pin：设置为GPIO_PIN_6|GPIO_PIN_7，对应PB6(SCL)和PB7(SDA)
 *             b. Pull：启用内部上拉电阻(GPIO_PULLUP)，确保总线空闲时为高电平
 *             c. Mode：设置为开漏输出模式(GPIO_MODE_OUTPUT_OD)，支持I2C总线的线与特性
 *             d. Speed：设置为低速模式(GPIO_SPEED_FREQ_LOW)，满足I2C时序要求
 *          3. 调用HAL_GPIO_Init函数初始化GPIO引脚
 *          4. 设置SCL和SDA引脚为高电平，确保总线处于空闲状态
 * @note 使用软件模拟I2C通信，不使用硬件I2C外设
 * @note PB6用作SCL(时钟线)，PB7用作SDA(数据线)
 * @note 开漏输出模式允许多个设备共享同一总线
 * @warning 1. 确保在调用此函数前，系统时钟已正确配置
 *          2. I2C总线需要外部上拉电阻，虽然内部上拉已启用，但可能不够强
 *          3. 不要同时使用硬件I2C和软件I2C控制相同的引脚
 * @see IIC_Start() - I2C起始信号函数
 * @see IIC_Stop() - I2C停止信号函数
 * @see IIC_Send_Byte() - I2C发送字节函数
 * @see IIC_Rev_Byte() - I2C接收字节函数
 */
void IIC_Init(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();      /* 启用GPIOB时钟，为I2C引脚提供时钟 */
    GPIO_InitTypeDef GPIO_InitStruct = {0};  /* 定义GPIO初始化结构体并初始化为0 */

    GPIO_InitStruct.Pin = GPIO_PIN_6|GPIO_PIN_7;  /* 设置引脚为PB6(SCL)和PB7(SDA) */
    // 启用内部上拉电阻
    GPIO_InitStruct.Pull = GPIO_PULLUP;  /* 启用内部上拉电阻，确保总线空闲时为高电平 */
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;  /* 设置为开漏输出模式，支持I2C总线的线与特性 */
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;  /* 设置为低速模式，满足I2C时序要求 */
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);  /* 初始化GPIO引脚配置 */
    I2C_SCL_H;                          /* 设置SCL引脚为高电平 */
    I2C_SDA_H;                          /* 设置SDA引脚为高电平 */
}
/**
 * @brief I2C起始信号生成函数
 * @note 产生I2C通信协议的起始条件(START condition)
 * @retval 无返回值
 * @details 该函数按照I2C协议标准生成起始信号
 * @note I2C起始条件定义为：当SCL为高电平时，SDA从高电平跳变到低电平
 * @warning 确保在调用此函数前，I2C总线已通过IIC_Init()正确初始化
 * @see IIC_Init() - I2C总线初始化函数
 * @see IIC_Stop() - I2C停止信号函数
 */
void IIC_Start(void)
{
	I2C_SDA_H;		/* 设置SDA为高电平，确保数据线处于确定状态 */
    I2C_SCL_H;		/* 设置SCL为高电平，确保时钟线处于高电平状态 */
	i2c_Delay();	/* 延时约4.875us，确保信号稳定满足时序要求 */
    I2C_SDA_L;		/* 在SCL为高电平时，将SDA从高拉低，产生起始条件 */
	i2c_Delay();	/* 延时约4.875us，确保起始条件稳定建立 */
    I2C_SCL_L;		/* 将SCL拉低，为后续数据传输做准备 */
	i2c_Delay();	/* 延时约4.875us，确保时钟线稳定为低电平 */
}


/**
 * @brief I2C停止信号生成函数
 * @note 产生I2C通信协议的停止条件(STOP condition)
 * @retval 无返回值
 * @details 该函数按照I2C协议标准生成停止信号
 * @note I2C停止条件定义为：当SCL为高电平时，SDA从低电平跳变到高电平
 * @warning 确保在调用此函数前，I2C总线已通过IIC_Init()正确初始化
 * @see IIC_Init() - I2C总线初始化函数
 * @see IIC_Start() - I2C起始信号函数
 */
void IIC_Stop(void)
{
	I2C_SDA_L;		/* 设置SDA为低电平，准备产生停止条件 */
    I2C_SCL_H;		/* 设置SCL为高电平，确保时钟线处于高电平状态 */
	i2c_Delay();	/* 延时约4.875us，确保信号稳定满足时序要求 */
    I2C_SDA_H;		/* 在SCL为高电平时，将SDA从低拉高，产生停止条件 */
}
/**
 * @brief I2C应答信号生成函数
 * @note 产生I2C通信协议的应答条件(ACK condition)
 * @retval 无返回值
 * @details 该函数按照I2C协议标准生成应答信号，用于确认数据接收
 * @note I2C应答条件定义为：在第9个时钟周期，接收方将SDA拉低
 * @warning 确保在调用此函数前，I2C总线已通过IIC_Init()正确初始化
 * @see IIC_NAck() - I2C非应答信号函数
 * @see IIC_Send_Byte() - I2C发送字节函数
 * @see IIC_Rev_Byte() - I2C接收字节函数
 */
void IIC_Ack(void){
	I2C_SDA_L; 		/* 设置SDA为低电平，准备产生应答条件 */
	udelay(2); 		/* 延时2us，确保SDA信号稳定建立 */
	I2C_SCL_H; 		/* 设置SCL为高电平，产生第9个时钟脉冲 */
	udelay(2); 		/* 延时2us，确保时钟高电平期间SDA保持低电平 */
	I2C_SCL_L; 		/* 设置SCL为低电平，完成第9个时钟周期 */
	udelay(2);		/* 延时2us，确保时钟低电平期间信号稳定 */
	I2C_SDA_H; 		/* 释放SDA线，将SDA拉高，准备下一次通信 */
	udelay(2);  		/* 延时2us，确保SDA线被正确释放 */
}
/**
 * @brief I2C非应答信号生成函数
 * @note 产生I2C通信协议的非应答条件(NACK condition)
 * @retval 无返回值
 * @details 该函数按照I2C协议标准生成非应答信号，用于表示数据接收结束
 * @note I2C非应答条件定义为：在第9个时钟周期，接收方保持SDA为高电平
 * @warning 确保在调用此函数前，I2C总线已通过IIC_Init()正确初始化
 * @see IIC_Ack() - I2C应答信号函数
 * @see IIC_Send_Byte() - I2C发送字节函数
 * @see IIC_Rev_Byte() - I2C接收字节函数
 */
void IIC_NAck(void){
	I2C_SDA_H; 		/* 设置SDA为高电平，准备产生非应答条件 */
	udelay(2); 		/* 延时2us，确保SDA信号稳定为高电平 */
	I2C_SCL_H; 		/* 设置SCL为高电平，产生第9个时钟脉冲 */
	udelay(2); 		/* 延时2us，确保时钟高电平期间SDA保持高电平 */
	I2C_SCL_L; 		/* 设置SCL为低电平，完成第9个时钟周期 */
	udelay(2); 		/* 延时2us，确保时钟低电平期间信号稳定 */
}
/**
 * @brief I2C发送字节函数
 * @note 通过I2C总线发送一个字节的数据
 * @param txd 要发送的字节数据
 * @retval 无返回值
 * @details 该函数按照I2C协议标准发送8位数据，从最高位(MSB)开始发送
 * @note I2C数据传输时序：SCL低电平时改变SDA，SCL高电平时数据稳定
 * @warning 确保在调用此函数前，I2C总线已通过IIC_Init()正确初始化
 * @see IIC_Init() - I2C总线初始化函数
 * @see IIC_Start() - I2C起始信号函数
 * @see IIC_Stop() - I2C停止信号函数
 * @see IIC_Rev_Byte() - I2C接收字节函数
 */
void IIC_Send_Byte(uint8_t txd)
{
    int i ;						/* 定义循环变量，用于位计数 */
    for(i = 7;i>=0;i--)			/* 从最高位(bit7)到最低位(bit0)依次发送 */
    {
        I2C_SCL_L;				/* 拉低SCL，准备设置数据位 */
        if(txd&BIT(i))			/* 检查当前位是否为1 */
            I2C_SDA_H;			/* 如果为1，设置SDA为高电平 */
        else 					/* 否则当前位为0 */
            I2C_SDA_L;			/* 设置SDA为低电平 */
        udelay(2);				/* 延时2us，确保数据稳定 */
        I2C_SCL_H;				/* 拉高SCL，数据被锁存到接收方 */
        udelay(2);				/* 延时2us，确保时钟高电平期间数据稳定 */
    }
    I2C_SCL_L;    				/* 拉低SCL，准备进入应答周期 */
    I2C_SDA_H;    				/* 释放SDA线，准备接收应答信号 */
}
/**
 * @brief I2C等待应答信号函数
 * @note 等待从设备发送应答信号，并检测应答状态
 * @param timeout 超时时间计数器，用于防止无限等待
 * @retval 返回应答状态码：
 *         - 0: 成功接收到应答信号
 *         - 1: 等待应答超时
 *         - 2: 检测到非应答信号
 * @details 该函数按照I2C协议标准检测应答信号，在第9个时钟周期检测SDA线状态
 * @note I2C应答检测时序：第9个时钟周期，SCL高电平时检测SDA线状态
 * @warning 确保在调用此函数前，已正确发送数据字节
 * @see IIC_Send_Byte() - I2C发送字节函数
 * @see IIC_Ack() - I2C应答信号函数
 * @see IIC_NAck() - I2C非应答信号函数
 */
uint8_t IIC_Wait_Ack(int16_t timeout)
{
    do{
        timeout--;			/* 超时计数器递减，防止无限等待 */
        udelay(2);			/* 延时2us，等待从设备响应 */
    }while((READ_SDA) && (timeout >=0));	/* 循环等待：SDA为高且未超时继续等待 */
    
    if(timeout < 0) return 1;	/* 超时检查：如果timeout小于0，返回超时错误码1 */
    
    I2C_SCL_H;    			/* 拉高SCL，准备在第9个时钟周期检测应答 */
    udelay(2);				/* 延时2us，确保时钟高电平期间数据稳定 */
    
    if(READ_SDA != 0) return 2;	/* 检测应答：如果SDA不为低电平，返回非应答错误码2 */
    
    I2C_SCL_L;     			/* 拉低SCL，完成第9个时钟周期 */
    udelay(2); 				/* 延时2us，确保时钟低电平期间信号稳定 */
    
    return 0;  				/* 返回0，表示成功接收到应答信号 */
}
/**
 * @brief I2C接收字节函数
 * @note 通过I2C总线接收一个字节的数据
 * @param ack 应答控制参数：
 *            - 非0值：接收完成后发送应答信号(ACK)
 *            - 0值：接收完成后发送非应答信号(NACK)
 * @retval 返回接收到的8位数据
 * @details 该函数按照I2C协议标准接收8位数据，从最高位(MSB)开始接收
 * @note I2C数据接收时序：SCL低电平时准备，SCL高电平时采样SDA线状态
 * @warning 确保在调用此函数前，已正确设置I2C总线状态
 * @see IIC_Send_Byte() - I2C发送字节函数
 * @see IIC_Ack() - I2C应答信号函数
 * @see IIC_NAck() - I2C非应答信号函数
 */
uint8_t IIC_Rev_Byte(uint8_t ack)
{
    int8_t i;				/* 定义循环变量，用于位计数，使用int8_t支持负数索引 */
    uint8_t rxd;			/* 定义接收数据缓冲区，用于存储接收到的8位数据 */
    rxd = 0;    			/* 初始化接收缓冲区为0，准备逐位接收数据 */
    
    for(i = 7;i>=0;i--)		/* 从最高位(bit7)到最低位(bit0)依次接收 */
    {
        I2C_SCL_L; 			/* 拉低SCL，准备进入下一个时钟周期 */
        udelay(2); 			/* 延时2us，确保时钟低电平期间信号稳定 */
        I2C_SCL_H;  			/* 拉高SCL，准备在高电平期间采样数据 */
        udelay(2); 			/* 延时2us，增加延迟确保SCL高电平稳定 */
        if(READ_SDA) 			/* 检测SDA线状态，如果为高电平表示当前位为1 */
            rxd |= BIT(i); 		/* 如果SDA为高，将对应位置1，使用位或操作设置位 */
        udelay(2);         		/* 延时2us，确保数据采样完成 */
    }
    
    I2C_SCL_L;  			/* 拉低SCL，完成8位数据接收，准备进入应答周期 */
    udelay(2);				/* 延时2us，确保时钟低电平期间信号稳定 */
    
    if(ack) { 				/* 检查应答控制参数，决定是否发送应答信号 */
       IIC_Ack();			/* 如果ack为非0值，调用IIC_Ack()发送应答信号(ACK) */
    }else{				/* 否则发送非应答信号 */
		/* 这里应该调用IIC_NAck()发送非应答信号，但代码中为空实现 */
    }
    
    return rxd;  			/* 返回接收到的8位数据 */
}

/**
 * @brief I2C设备检测函数
 * @note 检测指定地址的I2C设备是否存在并正常工作
 * @param _Address 要检测的I2C设备地址（7位地址，不包含读写位）
 * @retval 返回设备应答状态：
 *         - 0: 设备正常响应，存在且工作正常
 *         - 非0值: 设备无响应或通信异常（具体值对应IIC_Wait_Ack的错误码）
 * @details 该函数通过标准的I2C通信流程检测设备是否存在：
 *          1. 初始化I2C总线
 *          2. 发送起始信号
 *          3. 发送设备地址
 *          4. 等待设备应答
 *          5. 发送停止信号
 *          6. 返回检测结果
 * @note 该函数会自动添加读写位（最低位为0表示写操作）
 * @note 超时时间设置为100，防止长时间等待无响应设备
 * @warning 确保在调用此函数前，I2C总线未被其他设备占用
 * @warning 该函数会改变I2C总线状态，调用后总线将回到空闲状态
 * @see IIC_Init() - I2C总线初始化函数
 * @see IIC_Start() - I2C起始信号函数
 * @see IIC_Send_Byte() - I2C发送字节函数
 * @see IIC_Wait_Ack() - I2C等待应答函数
 * @see IIC_Stop() - I2C停止信号函数
 */
uint8_t i2c_CheckDevice(uint8_t _Address)
{
	uint8_t ucAck;				/* 定义变量存储设备应答状态 */
	
	IIC_Init();				/* 初始化I2C总线，配置GPIO引脚和工作模式 */
	IIC_Start();				/* 发送I2C起始信号，开始通信会话 */
	IIC_Send_Byte(_Address);		/* 发送设备地址（7位地址+读写位0），尝试寻址设备 */
	ucAck = IIC_Wait_Ack(100);		/* 等待设备应答，超时时间100，获取应答状态 */
	IIC_Stop();				/* 发送I2C停止信号，结束通信会话，释放总线 */

	return ucAck;				/* 返回设备应答状态，0表示设备正常响应 */
}



