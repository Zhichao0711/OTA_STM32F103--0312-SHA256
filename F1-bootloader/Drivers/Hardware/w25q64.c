#include "w25q64.h"

#include "spi.h"

#define W25Q64_CMD_READ_STATUS 0x05U
#define W25Q64_CMD_WRITE_ENABLE 0x06U
#define W25Q64_CMD_READ_DATA 0x03U
#define W25Q64_CMD_PAGE_PROGRAM 0x02U
#define W25Q64_CMD_BLOCK_ERASE_64K 0xD8U
#define W25Q64_PAGE_SIZE 256U
#define W25Q64_BLOCK_SIZE (64UL * 1024UL)

/*
 * 功能: 通过 SPI 发送一个字节并读取从机返回值。
 * 参数: tx_byte - 函数输入参数。
 * 返回: 8 位状态值或布尔结果。
 */
static uint8_t W25Q64_TransferByte(uint8_t tx_byte)
{
    HAL_StatusTypeDef status;
    uint8_t rx_byte;

    rx_byte = 0U;
    /* SPI 为全双工接口，发送一个字节的同时即可采回从机返回值。 */
    status = HAL_SPI_TransmitReceive(&hspi1, &tx_byte, &rx_byte, 1U, TIMEOUT);
    if (status != HAL_OK)
    {
        return 0xFFU;
    }

    return rx_byte;
}

/*
 * 功能: 在片选已拉低的前提下连续写出一段字节流。
 * 参数: write_buffer - 数据写入缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void W25Q64_WriteBytes(const uint8_t *write_buffer, uint16_t len)
{
    uint16_t index;

    /* 在片选有效期间顺序发送整段命令参数或页数据。 */
    for (index = 0U; index < len; index++)
    {
        (void)W25Q64_TransferByte(write_buffer[index]);
    }
}

/*
 * 功能: 在片选已拉低的前提下连续读取一段字节流。
 * 参数: read_buffer - 数据读取缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void W25Q64_ReadBytes(uint8_t *read_buffer, uint16_t len)
{
    uint16_t index;

    /* 通过持续发送空字节时钟，把 Flash 输出的数据顺序读回。 */
    for (index = 0U; index < len; index++)
    {
        read_buffer[index] = W25Q64_TransferByte(0xFFU);
    }
}

/*
 * 功能: 向 W25Q64 发送命令字和 24 位地址。
 * 参数: command - 命令字节或命令字符。
 *       address - 线性地址或 24 位地址值。
 * 返回: 无。
 */
static void W25Q64_SendCommandAddress(uint8_t command, uint32_t address)
{
    /* W25Q64 的 24 位地址按高字节在前的顺序发送。 */
    W25Q64_TransferByte(command);
    W25Q64_TransferByte((uint8_t)((address >> 16) & 0xFFU));
    W25Q64_TransferByte((uint8_t)((address >> 8) & 0xFFU));
    W25Q64_TransferByte((uint8_t)(address & 0xFFU));
}

/*
 * 功能: 置位 W25Q64 的写使能锁存位。
 * 参数: 无。
 * 返回: 无。
 */
static void W25Q64_EnableWrite(void)
{
    /* 擦除和编程前必须先置位写使能锁存位。 */
    CS_ENABLE;
    W25Q64_TransferByte(W25Q64_CMD_WRITE_ENABLE);
    CS_DISABLE;
}

/*
 * 功能: 轮询状态寄存器，等待 W25Q64 结束忙状态。
 * 参数: 无。
 * 返回: 无。
 */
static void W25Q64_WaitBusy(void)
{
    uint8_t status;

    do
    {
        /* 循环读取状态寄存器 bit0，直到内部擦写流程结束。 */
        CS_ENABLE;
        W25Q64_TransferByte(W25Q64_CMD_READ_STATUS);
        status = W25Q64_TransferByte(0xFFU);
        CS_DISABLE;
    } while ((status & 0x01U) != 0U);
}

/*
 * 功能: 初始化 W25Q64 所需的 SPI 接口并释放片选。
 * 参数: 无。
 * 返回: 无。
 */
void W25Q64_Init(void)
{
    /* 上电后先释放片选，避免 SPI 初始化期间误触发命令。 */
    CS_DISABLE;
    MX_SPI1_Init();
}

/*
 * 功能: 擦除指定编号的 64 KiB Flash 块。
 * 参数: block_num - 外部 Flash 块号。
 * 返回: 无。
 */
void W25Q64_Erase64K(uint8_t block_num)
{
    uint32_t address;

    /* 把块号换算成 64 KiB 擦除命令要求的基地址。 */
    address = (uint32_t)block_num * W25Q64_BLOCK_SIZE;

    /* 只有在空闲状态下才能开始新的擦除命令。 */
    W25Q64_WaitBusy();
    W25Q64_EnableWrite();

    CS_ENABLE;
    W25Q64_SendCommandAddress(W25Q64_CMD_BLOCK_ERASE_64K, address);
    CS_DISABLE;

    W25Q64_WaitBusy();
}

/*
 * 功能: 向指定页写入一整页 256 字节数据。
 * 参数: write_buffer - 数据写入缓冲区。
 *       page_num - 页编号。
 * 返回: 无。
 */
void W25Q64_PageWrite(const uint8_t *write_buffer, uint16_t page_num)
{
    uint32_t address;

    if (write_buffer == NULL)
    {
        return;
    }

    /* 页编程地址按 256 字节对齐，整页写入提升吞吐。 */
    address = (uint32_t)page_num * W25Q64_PAGE_SIZE;

    W25Q64_WaitBusy();
    W25Q64_EnableWrite();

    /* 在片选保持有效的同一事务内完成命令、地址和整页数据发送。 */
    CS_ENABLE;
    W25Q64_SendCommandAddress(W25Q64_CMD_PAGE_PROGRAM, address);
    W25Q64_WriteBytes(write_buffer, W25Q64_PAGE_SIZE);
    CS_DISABLE;

    W25Q64_WaitBusy();
}

/*
 * 功能: 从 W25Q64 指定地址读取任意长度数据。
 * 参数: read_buffer - 数据读取缓冲区。
 *       address - 线性地址或 24 位地址值。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
void W25Q64_Read(uint8_t *read_buffer, uint32_t address, uint16_t len)
{
    if ((read_buffer == NULL) || (len == 0U))
    {
        return;
    }

    /* 先等待内部忙状态结束，再发起顺序读命令。 */
    W25Q64_WaitBusy();

    CS_ENABLE;
    W25Q64_SendCommandAddress(W25Q64_CMD_READ_DATA, address);
    W25Q64_ReadBytes(read_buffer, len);
    CS_DISABLE;
}
