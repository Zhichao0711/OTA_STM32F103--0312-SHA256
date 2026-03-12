#include "main.h"
#include "AT24C02.h"
#include "iic.h"
#include "usart.h"
#include "driver_timer.h"

/**
 * @brief 向AT24C02 EEPROM指定地址写入一个字节数据
 * @note 实现AT24C02的单字节写入操作，遵循I2C协议规范
 * @param addr 写入地址，范围0x00-0xFF（AT24C02容量为256字节）
 * @param wdata 要写入的字节数据
 * @retval uint8_t 返回值表示操作结果：
 *         - 0：写入成功
 *         - 1：发送设备地址+写命令后等待ACK失败
 *         - 2：发送内存地址后等待ACK失败
 *         - 3：发送数据后等待ACK失败
 * @details 该函数执行以下操作：
 *          1. 发送I2C起始信号
 *          2. 发送AT24C02设备地址+写命令
 *          3. 发送要写入的内存地址
 *          4. 发送要写入的数据字节
 *          5. 发送I2C停止信号
 *          6. 等待AT24C02完成内部写入周期（5毫秒）
 * @warning 1. 写入地址必须在0x00-0xFF范围内
 *          2. AT24C02写入后需要等待内部写入周期完成，否则会导致写入失败
 * @see AT24C02_ReadByte() - 从AT24C02读取一个字节
 * @see AT24C02_WritePage() - 向AT24C02写入一页数据（16字节）
 */
uint8_t AT24C02_WriteByte(uint8_t addr,uint8_t wdata){
    IIC_Start();                     /* 发送I2C起始信号 */
    IIC_Send_Byte(AT24C02_WADDR);    /* 发送AT24C02设备地址+写命令 */
    if(IIC_Wait_Ack(100) != 0)  return 1;  /* 等待ACK，超时100ms，失败返回1 */
    
    IIC_Send_Byte(addr);             /* 发送要写入的内存地址 */
    if(IIC_Wait_Ack(100) != 0)  return 2;  /* 等待ACK，超时100ms，失败返回2 */
    
    IIC_Send_Byte(wdata);            /* 发送要写入的数据字节 */    
    if(IIC_Wait_Ack(100) != 0)  return 3;  /* 等待ACK，超时100ms，失败返回3 */  
    
    IIC_Stop();                      /* 发送I2C停止信号 */
    
    /* 等待AT24C02完成内部写入周期（通常需要几毫秒） */
    mdelay(5);   
    
    return 0;                        /* 写入成功，返回0 */
}

/**
 * @brief 向AT24C02 EEPROM写入一页数据（16字节）
 * @note 实现AT24C02的页写入操作，遵循I2C协议规范，利用AT24C02的页写入缓冲区提高写入效率
 * @param addr 起始写入地址，范围0x00-0xFF（AT24C02容量为256字节）
 * @param wdata 指向要写入数据缓冲区的指针，缓冲区至少包含16字节有效数据
 * @retval uint8_t 返回值表示操作结果：
 *         - 0：页写入成功
 *         - 1：发送设备地址+写命令后等待ACK失败
 *         - 2：发送起始内存地址后等待ACK失败
 *         - 3-18：发送第i个数据字节后等待ACK失败（3+i，i从0到15）
 * @details 该函数执行以下操作：
 *          1. 发送I2C起始信号
 *          2. 发送AT24C02设备地址+写命令
 *          3. 发送起始内存地址
 *          4. 连续发送16个字节的数据到页写入缓冲区
 *          5. 发送I2C停止信号
 *          6. 等待AT24C02完成内部写入周期（5毫秒）
 * @warning 1. 写入地址必须在0x00-0xFF范围内
 *          2. AT24C02页写入时，起始地址后的数据会自动递增，但超过当前页边界时会回卷到页首
 *          3. 数据缓冲区必须包含至少16字节有效数据，否则可能导致内存访问越界
 *          4. AT24C02写入后需要等待内部写入周期完成，否则会导致写入失败
 * @see AT24C02_WriteByte() - 向AT24C02写入单个字节
 * @see AT24C02_ReadData() - 从AT24C02读取多个字节
 */
uint8_t AT24C02_WritePage(uint8_t addr,uint8_t *wdata){
    uint8_t i;
    IIC_Start();                     /* 发送I2C起始信号 */
    IIC_Send_Byte(AT24C02_WADDR);    /* 发送AT24C02设备地址+写命令 */
    if(IIC_Wait_Ack(100) != 0)  return 1;  /* 等待ACK，超时100ms，失败返回1 */
    
    IIC_Send_Byte(addr);             /* 发送起始内存地址 */
    if(IIC_Wait_Ack(100) != 0)  return 2;  /* 等待ACK，超时100ms，失败返回2 */
    
    for(i = 0;i < 16;i++){           /* 循环发送16个字节数据 */
        IIC_Send_Byte(wdata[i]);     /* 发送第i个数据字节 */
        if(IIC_Wait_Ack(100) != 0)  return 3+i;  /* 等待ACK，超时100ms，失败返回3+i */
    }
    
    IIC_Stop();                      /* 发送I2C停止信号 */
    
    /* 等待AT24C02完成内部写入周期（通常需要几毫秒） */
    mdelay(5);   
    
    return 0;                        /* 页写入成功，返回0 */
}

/**
 * @brief 从AT24C02 EEPROM读取指定长度的数据
 * @note 实现AT24C02的随机读取操作，遵循I2C协议规范，支持连续读取多个字节
 * @param addr 起始读取地址，范围0x00-0xFF（AT24C02容量为256字节）
 * @param rdata 指向存储读取数据的缓冲区指针，缓冲区必须足够大以容纳len字节数据
 * @param len 要读取的数据长度，范围1-256字节（受AT24C02容量限制）
 * @retval uint8_t 返回值表示操作结果：
 *         - 0：读取成功
 *         - 1：发送设备地址+写命令（设置读取地址阶段）后等待ACK失败
 *         - 2：发送内存地址后等待ACK失败
 *         - 3：发送设备地址+读命令后等待ACK失败
 * @details 该函数执行以下操作：
 *          1. 发送I2C起始信号
 *          2. 发送AT24C02设备地址+写命令（设置读取地址阶段）
 *          3. 发送要读取的起始内存地址
 *          4. 发送I2C重复起始信号
 *          5. 发送AT24C02设备地址+读命令
 *          6. 连续读取数据：
 *             - 对于前len-1个字节，每读取一个字节后发送ACK
 *             - 对于最后一个字节，读取后发送NACK
 *          7. 发送I2C停止信号
 * @warning 1. 读取地址和长度的组合必须在AT24C02的有效范围内（0x00-0xFF）
 *          2. 接收缓冲区必须有足够的空间，否则会导致内存访问越界
 *          3. 读取过程中如果发生ACK/NACK错误，会立即返回错误码
 * @see AT24C02_ReadByte() - 从AT24C02读取单个字节
 * @see AT24C02_WriteData() - 向AT24C02写入数据（如果有此函数的话）
 */
uint8_t AT24C02_ReadData(uint8_t addr,uint8_t *rdata,uint16_t len){
    uint8_t i ;
    IIC_Start();                     /* 发送I2C起始信号 */
    IIC_Send_Byte(AT24C02_WADDR);    /* 发送AT24C02设备地址+写命令（设置读取地址阶段） */
    if(IIC_Wait_Ack(100) != 0)  return 1;  /* 等待ACK，超时100ms，失败返回1 */
    
    IIC_Send_Byte(addr);             /* 发送要读取的起始内存地址 */
    if(IIC_Wait_Ack(100) != 0)  return 2;  /* 等待ACK，超时100ms，失败返回2 */
    
    IIC_Start();                     /* 发送I2C重复起始信号 */
    IIC_Send_Byte(AT24C02_RADDR);    /* 发送AT24C02设备地址+读命令 */
    if(IIC_Wait_Ack(100) != 0)  return 3;  /* 等待ACK，超时100ms，失败返回3 */
    
    for(i = 0;i < len - 1;i++){       /* 循环读取前len-1个字节 */
        rdata[i] = IIC_Rev_Byte(1);   /* 读取数据并发送ACK */
    }
    rdata[len - 1] = IIC_Rev_Byte(0); /* 读取最后一个字节并发送NACK */
    
    IIC_Stop();                      /* 发送I2C停止信号 */
    return 0;                        /* 读取成功，返回0 */
}

/**
 * @brief 从AT24C02 EEPROM指定地址读取一个字节数据
 * @note 实现AT24C02的随机读取操作，遵循I2C协议规范，通过"先写后读"的方式实现随机地址访问
 * @param addr 读取地址，范围0x00-0xFF（AT24C02容量为256字节）
 * @retval uint8_t 返回值表示操作结果：
 *         - 成功：返回从指定地址读取到的字节数据
 *         - 失败：返回错误码1-3，分别表示不同阶段的I2C通信失败
 * @details 该函数执行以下操作：
 *          1. 发送I2C起始信号
 *          2. 发送AT24C02设备地址+写命令（设置读取地址阶段）
 *          3. 发送要读取的内存地址
 *          4. 发送I2C重复起始信号
 *          5. 发送AT24C02设备地址+读命令
 *          6. 读取一个字节数据（发送NACK表示单字节读取结束）
 *          7. 发送I2C停止信号
 *          8. 返回读取到的数据
 * @warning 1. 读取地址必须在0x00-0xFF范围内
 *          2. 若I2C通信过程中发生错误，将返回相应错误码而非有效数据
 *          3. 错误码含义：
 *             - 1：发送设备地址+写命令后等待ACK失败
 *             - 2：发送内存地址后等待ACK失败
 *             - 3：发送设备地址+读命令后等待ACK失败
 * @see AT24C02_WriteByte() - 向AT24C02写入一个字节
 * @see AT24C02_ReadData() - 从AT24C02读取多个字节
 */
uint8_t AT24C02_ReadByte(uint8_t addr)
{
    uint8_t data;
    
    // 第一步：发送要读取的内存地址（设置读取指针）
    IIC_Start();                          // 发送I2C起始信号，开始通信
    IIC_Send_Byte(AT24C02_WADDR);         // 发送AT24C02设备地址+写命令，进入地址设置模式
    if (IIC_Wait_Ack(100) != 0) return 1; // 等待ACK应答，超时100ms，失败返回错误码1
    
    IIC_Send_Byte(addr);                   // 发送要读取的内存地址，设置AT24C02内部地址指针
    if (IIC_Wait_Ack(100) != 0) return 2; // 等待ACK应答，超时100ms，失败返回错误码2
    
    // 第二步：重新发送起始信号并读取数据（切换到读取模式）
    IIC_Start();                          // 发送I2C重复起始信号，不终止通信直接切换模式
    IIC_Send_Byte(AT24C02_RADDR);         // 发送AT24C02设备地址+读命令，切换到数据读取模式
    if (IIC_Wait_Ack(100)) return 3;      // 等待ACK应答，超时100ms，失败返回错误码3
    
    data = IIC_Rev_Byte(0);               // 读取一个字节数据，参数0表示发送NACK（单字节读取结束）
    IIC_Stop();                           // 发送I2C停止信号，结束通信
    
    return data;                          // 返回读取到的字节数据
}
/**
 * @brief 检测AT24C02 EEPROM设备是否正常连接
 * @note 通过I2C协议检测AT24C02设备的存在性，是AT24C02操作前的常用准备步骤
 * @param 无
 * @retval uint8_t 返回值表示检测结果：
 *         - 0：AT24C02设备检测成功，设备正常连接
 *         - 1：AT24C02设备检测失败，设备未连接或通信异常
 * @details 该函数执行以下操作：
 *          1. 调用i2c_CheckDevice函数检测AT24C02设备地址(AT24C02_WADDR)
 *          2. 如果检测成功，返回0表示设备存在
 *          3. 如果检测失败，发送I2C停止信号确保总线释放，然后返回1表示设备不存在
 * @warning 1. 在使用AT24C02的其他功能前，建议先调用此函数确认设备连接状态
 *          2. 检测失败可能是由于硬件连接问题、电源问题或I2C总线冲突导致
 * @see i2c_CheckDevice() - 底层I2C设备检测函数
 * @see AT24C02_WriteByte() - 向AT24C02写入数据的函数
 * @see AT24C02_ReadByte() - 从AT24C02读取数据的函数
 */
uint8_t ee_CheckOk(void)
{
    if (i2c_CheckDevice(AT24C02_WADDR) == 0)  /* 调用底层I2C设备检测函数 */
    {
        return 0;  /* 检测成功，返回0表示AT24C02设备存在 */
    }
    else
    {
        IIC_Stop();  /* 检测失败，发送I2C停止信号释放总线 */     
        return 1;    /* 返回1表示AT24C02设备不存在或通信异常 */
    }
}
/**
 * @brief 从AT24C02 EEPROM读取OTA更新信息
 * @note 该函数用于读取存储在AT24C02中的OTA（Over-The-Air）更新相关信息，
 *       包括版本号、更新标志等OTA升级所需的关键参数
 * @param 无
 * @retval 无
 * @details 该函数执行以下操作：
 *          1. 使用memset函数将OTA_Info结构体清空，确保读取前结构体状态干净
 *          2. 调用AT24C02_ReadData函数从AT24C02的起始地址(0x00)开始读取数据
 *          3. 读取长度为OTA_INFOCB_SIZE字节的数据到OTA_Info结构体中
 * @warning 1. 调用此函数前应确保AT24C02设备已正常初始化且连接良好
 *          2. OTA_Info结构体的定义必须与写入时的结构完全一致，否则会导致数据解析错误
 *          3. 读取的数据长度OTA_INFOCB_SIZE必须与OTA_Info结构体大小匹配
 * @see AT24C02_ReadData() - 从AT24C02读取数据的底层函数
 * @see AT24C02_WriteOTAInfo() - 向AT24C02写入OTA信息的对应函数
 * @see OTA_Info - 存储OTA信息的全局结构体变量
 * @see OTA_INFOCB_SIZE - OTA信息结构体的大小定义
 */
void AT24C02_ReadOTAInfo(void)
{
    memset(&OTA_Info, 0, OTA_INFOCB_SIZE);  /* 清空OTA_Info结构体，准备接收数据 */
    AT24C02_ReadData(0, (uint8_t *)&OTA_Info, OTA_INFOCB_SIZE);  /* 从AT24C02读取OTA信息 */
}
/**
 * @brief 向AT24C02 EEPROM写入OTA更新信息
 * @note 该函数用于将OTA（Over-The-Air）更新相关信息写入AT24C02 EEPROM，
 *       包括版本号、更新标志等OTA升级所需的关键参数，采用页写入方式提高效率
 * @param 无
 * @retval 无
 * @details 该函数执行以下操作：
 *          1. 将OTA_Info结构体指针转换为uint8_t类型指针，实现按字节访问
 *          2. 循环调用AT24C02_WritePage函数，每次写入16字节数据（一页）
 *          3. 循环次数根据OTA_INFOCB_SIZE/16计算，确保完整写入所有OTA信息
 *          4. 每次页写入后延迟5毫秒，等待AT24C02完成内部写入周期
 * @warning 1. 调用此函数前应确保AT24C02设备已正常初始化且连接良好
 *          2. OTA_Info结构体的定义必须与读取时的结构完全一致，否则会导致数据解析错误
 *          3. 写入的数据长度OTA_INFOCB_SIZE必须是16的倍数，否则会导致部分数据未写入
 *          4. 写入过程中应避免电源中断，否则可能导致数据损坏
 * @see AT24C02_WritePage() - 向AT24C02写入一页数据的底层函数
 * @see AT24C02_ReadOTAInfo() - 从AT24C02读取OTA信息的对应函数
 * @see OTA_Info - 存储OTA信息的全局结构体变量
 * @see OTA_INFOCB_SIZE - OTA信息结构体的大小定义
 */
void AT24C02_WriteOTAInfo(void)
{
    uint8_t i;
    uint8_t *wptr;    
    wptr =(uint8_t *)&OTA_Info;     /* 将OTA_Info结构体转换为uint8_t指针，实现按字节访问 */
    for(i = 0;i<OTA_INFOCB_SIZE/16;i++)  /* 循环写入所有页，每页16字节 */
    {
        AT24C02_WritePage(i*16,wptr+i*16);  /* 写入第i页数据 */
        mdelay(5);  /* 等待AT24C02完成内部写入周期 */
    }
}

void M24C02_WriteOTAInfo(void)
{
    uint8_t i;
    uint8_t *wptr;    
    wptr =(uint8_t *)&OTA_Info; 
    for(i = 0;i<OTA_INFOCB_SIZE/16  ;i++)
    {
        AT24C02_WritePage(i*16,wptr+i*16);
        mdelay(5);
    }
}

void AT24C02_Test(void){
	uint8_t rbuff[2];
	uint8_t ret, ret1, ret2;

	// 1. 检测设备
	ret = i2c_CheckDevice(AT24C02_WADDR);
	printf("Device check: %d\n", ret);

	// 2. 写入数据
	if (AT24C02_WriteByte(0, 0xAA) == 0) {
		printf("Write 0xAA to address 0 successful\n");
		mdelay(100);  // 等待写入完成
	}

	// 4. 测试读取多个字节
	ret2 = AT24C02_ReadData(0,rbuff,2);
	printf("Read result: ret2=%d, rbuff[0]=0x%02X, rbuff[1]=0x%02X\n", ret2, rbuff[0], rbuff[1]);

	// 5. 检查EEPROM状态
	ret1 = ee_CheckOk();
	printf("EEPROM check: %d\n", ret1);
	
	uint16_t i ;
	int ret3 ;
	// 1. 检测设备
	ret3 = i2c_CheckDevice(AT24C02_WADDR);
	printf("Device check: %d\n", ret3);	
	for(i = 0;i < 256 ;i++){	
		AT24C02_WriteByte(i, i);
		mdelay(5);	
	}
	AT24C02_ReadData(0,rbuff,256);
	for(i = 0;i < 256 ;i++){	
		printf("地址%d = %x\r\n",i,rbuff[i]);
	}
}
