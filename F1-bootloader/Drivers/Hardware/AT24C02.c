#include "AT24C02.h"

#include "driver_timer.h"
#include "iic.h"
#include "main.h"

#define AT24C02_PAGE_SIZE 16U
#define AT24C02_WRITE_DELAY_MS 5U

/* Start a write transaction and position the internal EEPROM address pointer. */
static uint8_t AT24C02_StartWriteTransaction(uint8_t addr)
{
    IIC_Start();
    IIC_Send_Byte(AT24C02_WADDR);
    if (IIC_Wait_Ack(100) != 0U)
    {
        IIC_Stop();
        return 1U;
    }

    IIC_Send_Byte(addr);
    if (IIC_Wait_Ack(100) != 0U)
    {
        IIC_Stop();
        return 2U;
    }

    return 0U;
}

/* Start a random-read transaction by switching from write to read mode. */
static uint8_t AT24C02_StartReadTransaction(uint8_t addr)
{
    uint8_t status;

    status = AT24C02_StartWriteTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    IIC_Start();
    IIC_Send_Byte(AT24C02_RADDR);
    if (IIC_Wait_Ack(100) != 0U)
    {
        IIC_Stop();
        return 3U;
    }

    return 0U;
}

/* Write one byte and wait for the EEPROM internal write cycle to finish. */
uint8_t AT24C02_WriteByte(uint8_t addr, uint8_t wdata)
{
    uint8_t status;

    status = AT24C02_StartWriteTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    IIC_Send_Byte(wdata);
    if (IIC_Wait_Ack(100) != 0U)
    {
        IIC_Stop();
        return 3U;
    }

    IIC_Stop();
    mdelay(AT24C02_WRITE_DELAY_MS);
    return 0U;
}

/* Write one full EEPROM page from a caller-provided 16-byte buffer. */
uint8_t AT24C02_WritePage(uint8_t addr, const uint8_t *wdata)
{
    uint8_t index;
    uint8_t status;

    if (wdata == NULL)
    {
        return 0xFFU;
    }

    status = AT24C02_StartWriteTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    for (index = 0U; index < AT24C02_PAGE_SIZE; index++)
    {
        IIC_Send_Byte(wdata[index]);
        if (IIC_Wait_Ack(100) != 0U)
        {
            IIC_Stop();
            return (uint8_t)(3U + index);
        }
    }

    IIC_Stop();
    mdelay(AT24C02_WRITE_DELAY_MS);
    return 0U;
}

/* Read an arbitrary number of bytes from EEPROM. */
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

    status = AT24C02_StartReadTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    for (index = 0U; index + 1U < len; index++)
    {
        rdata[index] = IIC_Rev_Byte(1U);
    }
    rdata[len - 1U] = IIC_Rev_Byte(0U);

    IIC_Stop();
    return 0U;
}

/* Read one byte and preserve the original single-byte API. */
uint8_t AT24C02_ReadByte(uint8_t addr)
{
    uint8_t data;
    uint8_t status;

    status = AT24C02_StartReadTransaction(addr);
    if (status != 0U)
    {
        return status;
    }

    data = IIC_Rev_Byte(0U);
    IIC_Stop();
    return data;
}

/* Check whether the AT24C02 responds on the software I2C bus. */
uint8_t ee_CheckOk(void)
{
    if (i2c_CheckDevice(AT24C02_WADDR) == 0U)
    {
        return 0U;
    }

    IIC_Stop();
    return 1U;
}

/* Reload OTA metadata from EEPROM into the global control block. */
void AT24C02_ReadOTAInfo(void)
{
    memset(&OTA_Info, 0, OTA_INFOCB_SIZE);
    (void)AT24C02_ReadData(0U, (uint8_t *)&OTA_Info, OTA_INFOCB_SIZE);
}

/* Store OTA metadata page-by-page and pad the final page when needed. */
void AT24C02_WriteOTAInfo(void)
{
    uint8_t page_buffer[AT24C02_PAGE_SIZE];
    uint8_t *source;
    uint16_t offset;
    uint16_t chunk_len;

    source = (uint8_t *)&OTA_Info;

    for (offset = 0U; offset < OTA_INFOCB_SIZE; offset += AT24C02_PAGE_SIZE)
    {
        chunk_len = (uint16_t)(OTA_INFOCB_SIZE - offset);
        if (chunk_len > AT24C02_PAGE_SIZE)
        {
            chunk_len = AT24C02_PAGE_SIZE;
        }

        memset(page_buffer, 0xFF, sizeof(page_buffer));
        memcpy(page_buffer, &source[offset], chunk_len);
        (void)AT24C02_WritePage((uint8_t)offset, page_buffer);
        mdelay(AT24C02_WRITE_DELAY_MS);
    }
}
