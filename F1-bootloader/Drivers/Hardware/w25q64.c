#include "w25q64.h"

#include "usart.h"
#include "driver_timer.h"
#include "spi.h"
/**
 * @brief SPI单字节全双工通信函数
 * @note 使用HAL库实现SPI1的单字节发送和接收操作
 * @param txd 要通过SPI发送的字节数据
 * @retval uint8_t 返回值表示SPI通信结果：
 *         - 成功：返回通过SPI接收到的字节数据
 *         - 失败：返回0xFF（-1的无符号表示）
 * @details 该函数执行以下操作：
 *          1. 定义HAL状态变量和接收数据缓冲区
 *          2. 调用HAL_SPI_TransmitReceive函数执行SPI全双工通信
 *             - 使用hspi1 SPI句柄
 *             - 发送txd参数指定的数据
 *             - 接收一个字节到RxData缓冲区
 *             - 发送/接收1个字节
 *             - 超时时间为TIMEOUT（毫秒）
 *          3. 检查通信状态：
 *             - 如果通信失败（status != HAL_OK），返回0xFF
 *             - 如果通信成功，返回接收到的数据RxData
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. 确保hspi1句柄已经正确配置
 *          3. TIMEOUT宏必须已经定义，建议设置合理的超时时间
 * @see HAL_SPI_TransmitReceive() - HAL库SPI全双工通信函数
 */
uint8_t SPI_SendByte(uint8_t txd)
{
  HAL_StatusTypeDef status;          /* HAL状态变量，用于检查SPI通信状态 */
  uint8_t RxData = 0;                /* 接收数据缓冲区，用于存储从SPI接收到的数据 */
  status = HAL_SPI_TransmitReceive(&hspi1, &txd, &RxData, 1, TIMEOUT);  /* 执行SPI全双工通信 */
  if(status != HAL_OK) return -1;    /* 如果通信失败，返回0xFF（-1的无符号表示） */      
  return RxData;                     /* 通信成功，返回接收到的数据 */
}

/**
 * @brief SPI多字节发送函数
 * @note 通过循环调用SPI_SendByte函数实现多字节数据的SPI发送操作
 * @param wdata 指向要发送数据缓冲区的指针（uint8_t类型数组）
 * @param len 要发送的数据字节数（uint16_t类型）
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 初始化循环计数器i
 *          2. 循环调用SPI_SendByte函数，依次发送wdata缓冲区中的每个字节
 *          3. 循环次数由len参数指定，确保发送指定长度的数据
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. 确保wdata指针指向有效的内存区域，且至少包含len个字节的数据
 *          3. 发送过程中CS（片选）信号需要由调用者控制
 * @see SPI_SendByte() - SPI单字节通信函数
 * @see W25Q64_PageWrite() - W25Q64页写入函数（调用此函数）
 */
void SPI_Write(uint8_t *wdata,uint16_t len)
{
    uint16_t i = 0;                     /* 循环计数器，用于遍历数据缓冲区 */
    for(i = 0;i<len;i++)                /* 循环len次，发送所有字节 */
    {
        SPI_SendByte(wdata[i]);         /* 调用SPI单字节函数发送当前字节 */
    }
}

/**
 * @brief SPI多字节接收函数
 * @note 通过循环调用SPI_SendByte函数实现多字节数据的SPI接收操作
 * @param rdata 指向接收数据缓冲区的指针（uint8_t类型数组），用于存储接收到的数据
 * @param len 要接收的数据字节数（uint16_t类型）
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 初始化循环计数器i
 *          2. 循环调用SPI_SendByte函数，每次发送0xFF作为虚拟数据
 *          3. 将SPI_SendByte返回的接收数据存储到rdata缓冲区中
 *          4. 循环次数由len参数指定，确保接收指定长度的数据
 * @note 在SPI全双工通信中，接收数据的同时必须发送数据，因此使用0xFF作为虚拟发送数据
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. 确保rdata指针指向有效的内存区域，且至少有len字节的存储空间
 *          3. 接收过程中CS（片选）信号需要由调用者控制
 * @see SPI_SendByte() - SPI单字节通信函数
 * @see W25Q64_Read1() - W25Q64数据读取函数（调用此函数）
 */
void SPI_Read(uint8_t *rdata,uint16_t len)
{
    uint16_t i = 0;                     /* 循环计数器，用于遍历接收数据缓冲区 */
    for(i = 0;i<len;i++)                /* 循环len次，接收所有字节 */
    {
        rdata[i] = SPI_SendByte(0xff);  /* 发送0xFF作为虚拟数据，同时接收实际数据 */
    }
}

void W25Q64_Init(void)
{
  CS_DISABLE;
  MX_SPI1_Init();
}
/**
 * @brief W25Q64 Flash忙等待函数
 * @note 通过读取状态寄存器检查W25Q64 Flash芯片是否处于忙状态
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 定义状态寄存器值变量res
 *          2. 进入do-while循环，持续检查Flash状态：
 *             a. 使能片选信号(CS_ENABLE)
 *             b. 发送读状态寄存器指令(0x05)
 *             c. 读取状态寄存器值到res变量
 *             d. 禁用片选信号(CS_DISABLE)
 *          3. 检查状态寄存器的忙标志位(BUSY位，bit0)：
 *             - 如果(res & 0x01) == 0x01，表示Flash仍处于忙状态，继续循环等待
 *             - 如果(res & 0x01) != 0x01，表示Flash空闲，退出循环
 * @note W25Q64 Flash在进行擦除、写入等操作时会进入忙状态，此时不能进行其他操作
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. 此函数会阻塞程序执行，直到Flash操作完成
 *          3. 在长时间操作(如全片擦除)时，可能需要较长的等待时间
 * @see SPI_SendByte() - SPI单字节通信函数
 * @see W25Q64_Enable() - W25Q64写使能函数
 * @see W25Q64_Erase64K() - W25Q64扇区擦除函数
 * @see W25Q64_PageWrite() - W25Q64页写入函数
 */
void W25Q64_WaitBusy(void)
{
  uint8_t res;                          /* 状态寄存器值变量，用于存储从Flash读取的状态 */
  do{
    CS_ENABLE;                          /* 使能片选信号，选择W25Q64 Flash芯片 */
    SPI_SendByte(0x05);                 /* 发送读状态寄存器指令(0x05) */
    res = SPI_SendByte(0xff);           /* 读取状态寄存器值 */
    CS_DISABLE;                         /* 禁用片选信号，结束SPI通信 */
  }while((res & 0x01) == 0x01 );        /* 检查忙标志位(bit0)，如果为1则继续等待 */
}
/**
 * @brief W25Q64 Flash写使能函数
 * @note 发送写使能指令(0x06)以允许对W25Q64 Flash进行写入或擦除操作
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 调用W25Q64_WaitBusy()等待Flash完成当前操作，确保芯片处于空闲状态
 *          2. 使能片选信号(CS_ENABLE)，选择W25Q64 Flash芯片
 *          3. 发送写使能指令(0x06)，设置状态寄存器的WEL(Write Enable Latch)位
 *          4. 禁用片选信号(CS_DISABLE)，结束SPI通信
 * @note W25Q64 Flash在进行写入或擦除操作前必须先发送写使能指令
 * @note 写使能状态在每次写入或擦除操作后会自动清除，需要重新发送写使能指令
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. 每次写入或擦除操作前都必须调用此函数
 *          3. 写使能指令只在发送后的下一个写入/擦除操作有效
 * @see W25Q64_WaitBusy() - W25Q64忙等待函数
 * @see SPI_SendByte() - SPI单字节通信函数
 * @see W25Q64_Erase64K() - W25Q64扇区擦除函数（调用此函数）
 * @see W25Q64_PageWrite() - W25Q64页写入函数（调用此函数）
 */
void W25Q64_Enable(void)
{
    W25Q64_WaitBusy();                  /* 等待Flash完成当前操作，确保芯片处于空闲状态 */
    CS_ENABLE;                          /* 使能片选信号，选择W25Q64 Flash芯片 */
    SPI_SendByte(0x06);                 /* 发送写使能指令(0x06) */
    CS_DISABLE;                         /* 禁用片选信号，结束SPI通信 */
}

/**
 * @brief W25Q64 Flash 64KB扇区擦除函数
 * @note 擦除W25Q64 Flash中指定的64KB扇区，擦除后扇区内所有数据变为0xFF
 * @param blkNum 要擦除的64KB扇区号，范围0-127（W25Q64总容量8MB，共128个64KB扇区）
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 定义4字节临时数组tmp，用于存储扇区擦除指令和地址
 *          2. 构建扇区擦除指令序列：
 *             a. tmp[0] = 0xD8：64KB扇区擦除指令
 *             b. tmp[1-3]：24位扇区地址，由blkNum*64*1024计算得到
 *                - tmp[1]：地址高8位(A23-A16)
 *                - tmp[2]：地址中8位(A15-A8)
 *                - tmp[3]：地址低8位(A7-A0)
 *          3. 调用W25Q64_WaitBusy()等待Flash完成当前操作
 *          4. 调用W25Q64_Enable()发送写使能指令
 *          5. 使能片选信号(CS_ENABLE)
 *          6. 调用SPI_Write()发送4字节擦除指令和地址
 *          7. 禁用片选信号(CS_DISABLE)
 *          8. 调用W25Q64_WaitBusy()等待擦除操作完成
 * @note 64KB扇区擦除是W25Q64 Flash的基本擦除单位之一，擦除时间通常为几百毫秒
 * @note 擦除操作不可逆，擦除后数据无法恢复
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. blkNum参数必须在有效范围内(0-127)，否则可能导致擦除错误区域
 *          3. 擦除操作会消耗Flash寿命，应避免不必要的擦除操作
 *          4. 擦除过程中不要断电，否则可能导致Flash损坏
 * @see W25Q64_WaitBusy() - W25Q64忙等待函数
 * @see W25Q64_Enable() - W25Q64写使能函数
 * @see SPI_Write() - SPI多字节发送函数
 */
void W25Q64_Erase64K(uint8_t blkNum)
{
    uint8_t tmp[4];                     /* 4字节临时数组，用于存储擦除指令和地址 */
    tmp[0] = 0xD8;                      /* 64KB扇区擦除指令 */
    tmp[1] = (blkNum*64*1024)>>16;      /* 计算并存储扇区地址高8位(A23-A16) */
    tmp[2] = (blkNum*64*1024)>>8;       /* 计算并存储扇区地址中8位(A15-A8) */
    tmp[3] = (blkNum*64*1024)>>0;       /* 计算并存储扇区地址低8位(A7-A0) */

    W25Q64_WaitBusy();                  /* 等待Flash完成当前操作，确保芯片处于空闲状态 */
    W25Q64_Enable();                    /* 发送写使能指令，允许擦除操作 */
    CS_ENABLE;                          /* 使能片选信号，选择W25Q64 Flash芯片 */
    SPI_Write(tmp,4);                   /* 发送4字节擦除指令和地址 */
    CS_DISABLE;                         /* 禁用片选信号，结束SPI通信 */
    W25Q64_WaitBusy();                  /* 等待擦除操作完成 */
}

/**
 * @brief W25Q64 Flash页写入函数
 * @note 向W25Q64 Flash的指定页写入256字节数据
 * @param wbuff 指向要写入数据缓冲区的指针（uint8_t类型数组），必须包含256字节数据
 * @param pageNum 要写入的页号，范围0-32767（W25Q64总容量8MB，共32768个256字节页）
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 定义4字节临时数组tmp，用于存储页写入指令和地址
 *          2. 构建页写入指令序列：
 *             a. tmp[0] = 0x02：页写入指令
 *             b. tmp[1-3]：24位页地址，由pageNum*256计算得到
 *                - tmp[1]：地址高8位(A23-A16)
 *                - tmp[2]：地址中8位(A15-A8)
 *                - tmp[3]：地址低8位(A7-A0)
 *          3. 调用W25Q64_WaitBusy()等待Flash完成当前操作
 *          4. 调用W25Q64_Enable()发送写使能指令
 *          5. 使能片选信号(CS_ENABLE)
 *          6. 调用SPI_Write()发送4字节页写入指令和地址
 *          7. 调用SPI_Write()发送256字节数据
 *          8. 禁用片选信号(CS_DISABLE)
 *          9. 调用W25Q64_WaitBusy()等待写入操作完成
 * @note W25Q64 Flash的页大小为256字节，写入操作不能跨页
 * @note 写入前目标区域必须已擦除，否则可能导致数据错误
 * @note 写入操作通常需要几毫秒完成
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. pageNum参数必须在有效范围内(0-32767)，否则可能导致写入错误区域
 *          3. wbuff指针必须指向有效的内存区域，且至少包含256字节数据
 *          4. 写入操作会消耗Flash寿命，应避免不必要的写入操作
 *          5. 写入过程中不要断电，否则可能导致Flash损坏
 * @see W25Q64_WaitBusy() - W25Q64忙等待函数
 * @see W25Q64_Enable() - W25Q64写使能函数
 * @see SPI_Write() - SPI多字节发送函数
 * @see W25Q64_Erase64K() - W25Q64扇区擦除函数
 */
void W25Q64_PageWrite(uint8_t *wbuff,uint16_t pageNum)
{
    uint8_t tmp[4];                     /* 4字节临时数组，用于存储写入指令和地址 */
    tmp[0] = 0x02;                      /* 页写入指令 */
    tmp[1] = (pageNum*256)>>16;         /* 计算并存储页地址高8位(A23-A16) */
    tmp[2] = (pageNum*256)>>8;          /* 计算并存储页地址中8位(A15-A8) */
    tmp[3] = (pageNum*256)>>0;          /* 计算并存储页地址低8位(A7-A0) */

    W25Q64_WaitBusy();                  /* 等待Flash完成当前操作，确保芯片处于空闲状态 */
    W25Q64_Enable();                    /* 发送写使能指令，允许写入操作 */
    CS_ENABLE;                          /* 使能片选信号，选择W25Q64 Flash芯片 */
    SPI_Write(tmp,4);                   /* 发送4字节页写入指令和地址 */
    SPI_Write(wbuff,256);               /* 发送256字节数据 */
    CS_DISABLE;                         /* 禁用片选信号，结束SPI通信 */
    W25Q64_WaitBusy();                  /* 等待写入操作完成 */
}

/**
 * @brief W25Q64 Flash数据读取函数
 * @note 从W25Q64 Flash的指定地址读取指定长度的数据
 * @param rbuff 指向接收数据缓冲区的指针（uint8_t类型数组），用于存储读取的数据
 * @param addr 要读取的起始地址，范围0-0x7FFFFF（W25Q64总容量8MB）
 * @param len 要读取的数据字节数（uint16_t类型）
 * @retval 无返回值
 * @details 该函数执行以下操作：
 *          1. 定义4字节临时数组tmp，用于存储读取指令和地址
 *          2. 构建读取指令序列：
 *             a. tmp[0] = 0x03：读取数据指令
 *             b. tmp[1-3]：24位读取地址
 *                - tmp[1]：地址高8位(A23-A16)
 *                - tmp[2]：地址中8位(A15-A8)
 *                - tmp[3]：地址低8位(A7-A0)
 *          3. 调用W25Q64_WaitBusy()等待Flash完成当前操作
 *          4. 使能片选信号(CS_ENABLE)
 *          5. 调用SPI_Write()发送4字节读取指令和地址
 *          6. 调用SPI_Read()读取指定长度的数据到rbuff缓冲区
 *          7. 禁用片选信号(CS_DISABLE)
 *          8. 调用W25Q64_WaitBusy()确保操作完成
 * @note W25Q64 Flash支持任意地址读取，可以跨页读取数据
 * @note 读取操作不会改变Flash中的数据，不需要写使能
 * @note 读取操作速度较快，通常在几十MHz的SPI时钟下可以高速读取
 * @warning 1. 确保在调用此函数前，SPI1已经正确初始化
 *          2. addr参数必须在有效范围内(0-0x7FFFFF)，否则可能导致读取错误区域
 *          3. rbuff指针必须指向有效的内存区域，且至少有len字节的存储空间
 *          4. 读取过程中不要断电，否则可能导致读取数据不完整
 * @see W25Q64_WaitBusy() - W25Q64忙等待函数
 * @see SPI_Write() - SPI多字节发送函数
 * @see SPI_Read() - SPI多字节接收函数
 * @see W25Q64_PageWrite() - W25Q64页写入函数
 */
void W25Q64_Read(uint8_t *rbuff,uint32_t addr,uint16_t len)
{
    uint8_t tmp[4];                     /* 4字节临时数组，用于存储读取指令和地址 */
    tmp[0] = 0x03;                      /* 读取数据指令 */
    tmp[1] = (addr)>>16;                /* 存储读取地址高8位(A23-A16) */
    tmp[2] = (addr)>>8;                 /* 存储读取地址中8位(A15-A8) */
    tmp[3] = (addr)>>0;                 /* 存储读取地址低8位(A7-A0) */

    W25Q64_WaitBusy();                  /* 等待Flash完成当前操作，确保芯片处于空闲状态 */
    CS_ENABLE;                          /* 使能片选信号，选择W25Q64 Flash芯片 */
    SPI_Write(tmp,4);                   /* 发送4字节读取指令和地址 */
    SPI_Read(rbuff,len);                /* 读取指定长度的数据到rbuff缓冲区 */
    CS_DISABLE;                         /* 禁用片选信号，结束SPI通信 */
    W25Q64_WaitBusy();                  /* 确保操作完成 */
}


void SPI_LoopbackTest(void) {
    uint8_t tx_data[8] = {0x55, 0xAA, 0x00, 0xFF, 0x12, 0x34, 0x56, 0x78};
    uint8_t rx_data[8] = {0};
    
    // ����1��SPI_Write + SPI_Read��ȫ˫��ģʽ��
    printf("\r\n=== SPI Loopback Test Start ===\r\n");
    SPI_Write(tx_data, 8);
    SPI_Read(rx_data, 8);
    
    // ��֤���������Ƿ��뷢��һ��
    uint8_t error = 0;
    for(int i = 0; i < 8; i++) {
        if(rx_data[i] != tx_data[i]) {
            printf("Error[%d]: TX=0x%02X, RX=0x%02X\r\n", i, tx_data[i], rx_data[i]);
            error = 1;
        }
    }
    if(!error) {
        printf("SPI Loopback Test PASS!\r\n");
    }
    
    // ����2��SPI1_ReadWriteByte �����ֽڲ���
    printf("\r\n=== Single Byte Test ===\r\n");
    for(uint8_t i = 0; i < 10; i++) {
        uint8_t rx = SPI_SendByte(i);
        printf("Send: 0x%02X, Receive: 0x%02X %s\r\n", 
               i, rx, (rx == i) ? "OK" : "FAIL");
    }
}
void W25Q64_Test(void){
	uint8_t wdata[256];
	uint8_t rdata[256];
	uint16_t i,j;
	W25Q64_Init();
	
	W25Q64_Erase64K(0);
	
	for(uint16_t i = 0;i<256;i++){
		for(uint16_t j = 0;j < 256;j++){
			wdata[j] = i;
		}
		W25Q64_PageWrite(wdata,i);
	}
	
	mdelay(50);
	
	for( i = 0;i<256;i++){
		W25Q64_Read(rdata,i*256,256);
		for( j = 0;j < 256;j++){
			printf("��ַ%d = %x \r\n",i*256+j,rdata[j]);
		}
	}	
}