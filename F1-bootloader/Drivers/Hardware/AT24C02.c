#include "AT24C02.h"

#include "driver_timer.h"
#include "iic.h"
#include "main.h"

#define AT24C02_PAGE_SIZE 16U
#define AT24C02_WRITE_DELAY_MS 5U

/*
 * 功能: 启动 AT24C02 写事务，并把内部地址指针定位到目标地址。
 * 参数: addr - 目标地址或寄存器地址。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 函数只完成器件寻址和地址字节发送，不负责写入实际数据。
 */
static uint8_t AT24C02_StartWriteTransaction(uint8_t addr)
{
    /* 先发送起始信号和器件写地址，申请本次 EEPROM 访问。 */
    IIC_Start();
    IIC_Send_Byte(AT24C02_WADDR);
    if (IIC_Wait_Ack(100) != 0U)
    {
        /* 器件未应答时立即发送停止信号，避免总线保持忙状态。 */
        IIC_Stop();
        return 1U;
    }

    /* 再写入内部地址指针，为后续读写操作定位目标单元。 */
    IIC_Send_Byte(addr);
    if (IIC_Wait_Ack(100) != 0U)
    {
        IIC_Stop();
        return 2U;
    }

    return 0U;
}

/*
 * 功能: 启动 AT24C02 随机读事务，先写入地址再切换到读模式。
 * 参数: addr - 目标地址或寄存器地址。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 随机读时序需要先发送写地址设置指针，再重新起始进入读地址。
 */
static uint8_t AT24C02_StartReadTransaction(uint8_t addr)
{
    uint8_t status;

    /* 随机读的第一阶段先走一次写事务，把内部地址指针指向目标位置。 */
    status = AT24C02_StartWriteTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    /* 再发送重复起始和读地址，切换到数据读出阶段。 */
    IIC_Start();
    IIC_Send_Byte(AT24C02_RADDR);
    if (IIC_Wait_Ack(100) != 0U)
    {
        IIC_Stop();
        return 3U;
    }

    return 0U;
}

/*
 * 功能: 向指定 EEPROM 地址写入单字节数据。
 * 参数: addr - 目标地址或寄存器地址。
 *       wdata - 待写入的数据或写入缓冲区。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 写入完成后会等待器件内部写周期结束。
 */
uint8_t AT24C02_WriteByte(uint8_t addr, uint8_t wdata)
{
    uint8_t status;

    /* 先完成器件寻址和内部地址定位。 */
    status = AT24C02_StartWriteTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    /* 发送单字节数据，并检查 EEPROM 是否正常应答。 */
    IIC_Send_Byte(wdata);
    if (IIC_Wait_Ack(100) != 0U)
    {
        IIC_Stop();
        return 3U;
    }

    /* 结束总线事务后等待内部写周期完成。 */
    IIC_Stop();
    mdelay(AT24C02_WRITE_DELAY_MS);
    return 0U;
}

/*
 * 功能: 从调用方缓冲区向 EEPROM 连续写入一页数据。
 * 参数: addr - 目标地址或寄存器地址。
 *       wdata - 待写入的数据或写入缓冲区。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 函数默认按 AT24C02 页大小顺序写入，并逐字节检查应答。
 */
uint8_t AT24C02_WritePage(uint8_t addr, const uint8_t *wdata)
{
    uint8_t index;
    uint8_t status;

    if (wdata == NULL)
    {
        return 0xFFU;
    }

    /* 先建立页写事务，后续按页边界连续发送 16 字节。 */
    status = AT24C02_StartWriteTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    for (index = 0U; index < AT24C02_PAGE_SIZE; index++)
    {
        /* 页写过程中每个字节都要等待一次从机应答。 */
        IIC_Send_Byte(wdata[index]);
        if (IIC_Wait_Ack(100) != 0U)
        {
            IIC_Stop();
            return (uint8_t)(3U + index);
        }
    }

    /* 写完一整页后等待 EEPROM 把页缓存落盘。 */
    IIC_Stop();
    mdelay(AT24C02_WRITE_DELAY_MS);
    return 0U;
}

/*
 * 功能: 从 EEPROM 指定地址开始连续读取若干字节。
 * 参数: addr - 目标地址或寄存器地址。
 *       rdata - 读取结果保存缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 最后一个字节会发送 NACK，符合 I2C 连续读结束时序。
 */
uint8_t AT24C02_ReadData(uint8_t addr, uint8_t *rdata, uint16_t len)
{
    uint16_t index;
    uint8_t status;

    if (rdata == NULL)
    {
        return 0xFFU;
    }

    if (len == 0U)
    {
        return 0U;
    }

    /* 建立随机读事务后，前面的字节都返回 ACK 继续读取。 */
    status = AT24C02_StartReadTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    for (index = 0U; index + 1U < len; index++)
    {
        rdata[index] = IIC_Rev_Byte(1U);
    }
    /* 最后一个字节返回 NACK，通知 EEPROM 本次连续读结束。 */
    rdata[len - 1U] = IIC_Rev_Byte(0U);

    IIC_Stop();
    return 0U;
}

/*
 * 功能: 读取 EEPROM 指定地址处的单字节数据。
 * 参数: addr - 目标地址或寄存器地址。
 * 返回: 8 位状态值或布尔结果。
 */
uint8_t AT24C02_ReadByte(uint8_t addr)
{
    uint8_t data;
    uint8_t status;

    /* 单字节读复用随机读事务，最后一个字节直接回 NACK。 */
    status = AT24C02_StartReadTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    data = IIC_Rev_Byte(0U);
    IIC_Stop();
    return data;
}

/*
 * 功能: 检查 AT24C02 是否在软件 I2C 总线上正常应答。
 * 参数: 无。
 * 返回: 8 位状态值或布尔结果。
 */
uint8_t ee_CheckOk(void)
{
    /* 通过地址应答判断器件是否在线，失败时补发停止信号释放总线。 */
    if (i2c_CheckDevice(AT24C02_WADDR) == 0U)
    {
        return 0U;
    }

    IIC_Stop();
    return 1U;
}

/*
 * 功能: 从 EEPROM 重新加载 OTA 元数据到全局控制块。
 * 参数: 无。
 * 返回: 无。
 */
void AT24C02_ReadOTAInfo(void)
{
    /* 先清空控制块，再从 EEPROM 起始地址完整恢复 OTA 元数据。 */
    memset(&OTA_Info, 0, OTA_INFOCB_SIZE);
    (void)AT24C02_ReadData(0U, (uint8_t *)&OTA_Info, OTA_INFOCB_SIZE);
}

/*
 * 功能: 将 OTA 元数据按页写回 EEPROM。
 * 参数: 无。
 * 返回: 无。
 * 说明: 最后不足一页的数据会补齐到页缓存后再写入。
 */
void AT24C02_WriteOTAInfo(void)
{
    uint8_t page_buffer[AT24C02_PAGE_SIZE];
    uint8_t *source;
    uint16_t offset;
    uint16_t chunk_len;

    source = (uint8_t *)&OTA_Info;

    for (offset = 0U; offset < OTA_INFOCB_SIZE; offset += AT24C02_PAGE_SIZE)
    {
        /* 逐页计算本轮长度，最后一页不足 16 字节时单独处理。 */
        chunk_len = (uint16_t)(OTA_INFOCB_SIZE - offset);
        if (chunk_len > AT24C02_PAGE_SIZE)
        {
            chunk_len = AT24C02_PAGE_SIZE;
        }

        /* 先用 0xFF 填充整页缓存，再拷贝有效元数据，避免脏数据残留。 */
        memset(page_buffer, 0xFF, sizeof(page_buffer));
        memcpy(page_buffer, &source[offset], chunk_len);
        (void)AT24C02_WritePage((uint8_t)offset, page_buffer);
        /* 额外保留页写恢复时间，降低连续写页时的应答失败概率。 */
        mdelay(AT24C02_WRITE_DELAY_MS);
    }
}
