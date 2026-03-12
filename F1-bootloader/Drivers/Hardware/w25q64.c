#include "w25q64.h"

#include "spi.h"

#define W25Q64_CMD_READ_STATUS 0x05U
#define W25Q64_CMD_WRITE_ENABLE 0x06U
#define W25Q64_CMD_READ_DATA 0x03U
#define W25Q64_CMD_PAGE_PROGRAM 0x02U
#define W25Q64_CMD_BLOCK_ERASE_64K 0xD8U
#define W25Q64_PAGE_SIZE 256U
#define W25Q64_BLOCK_SIZE (64UL * 1024UL)

/* Transfer one byte over SPI and return the value sampled on MISO. */
static uint8_t W25Q64_TransferByte(uint8_t tx_byte)
{
    HAL_StatusTypeDef status;
    uint8_t rx_byte;

    rx_byte = 0U;
    status = HAL_SPI_TransmitReceive(&hspi1, &tx_byte, &rx_byte, 1U, TIMEOUT);
    if (status != HAL_OK)
    {
        return 0xFFU;
    }

    return rx_byte;
}

/* Write a byte buffer while the flash chip-select is already asserted. */
static void W25Q64_WriteBytes(const uint8_t *write_buffer, uint16_t len)
{
    uint16_t index;

    for (index = 0U; index < len; index++)
    {
        (void)W25Q64_TransferByte(write_buffer[index]);
    }
}

/* Read a byte buffer while the flash chip-select is already asserted. */
static void W25Q64_ReadBytes(uint8_t *read_buffer, uint16_t len)
{
    uint16_t index;

    for (index = 0U; index < len; index++)
    {
        read_buffer[index] = W25Q64_TransferByte(0xFFU);
    }
}

/* Send an opcode followed by a 24-bit address. */
static void W25Q64_SendCommandAddress(uint8_t command, uint32_t address)
{
    W25Q64_TransferByte(command);
    W25Q64_TransferByte((uint8_t)((address >> 16) & 0xFFU));
    W25Q64_TransferByte((uint8_t)((address >> 8) & 0xFFU));
    W25Q64_TransferByte((uint8_t)(address & 0xFFU));
}

/* Set the write-enable latch before erase or program commands. */
static void W25Q64_EnableWrite(void)
{
    CS_ENABLE;
    W25Q64_TransferByte(W25Q64_CMD_WRITE_ENABLE);
    CS_DISABLE;
}

/* Wait until the BUSY bit in status register-1 is cleared. */
static void W25Q64_WaitBusy(void)
{
    uint8_t status;

    do
    {
        CS_ENABLE;
        W25Q64_TransferByte(W25Q64_CMD_READ_STATUS);
        status = W25Q64_TransferByte(0xFFU);
        CS_DISABLE;
    } while ((status & 0x01U) != 0U);
}

/* Initialize the SPI peripheral and release the flash chip-select line. */
void W25Q64_Init(void)
{
    CS_DISABLE;
    MX_SPI1_Init();
}

/* Erase the selected 64 KiB block before reusing it for a firmware image. */
void W25Q64_Erase64K(uint8_t block_num)
{
    uint32_t address;

    address = (uint32_t)block_num * W25Q64_BLOCK_SIZE;

    W25Q64_WaitBusy();
    W25Q64_EnableWrite();

    CS_ENABLE;
    W25Q64_SendCommandAddress(W25Q64_CMD_BLOCK_ERASE_64K, address);
    CS_DISABLE;

    W25Q64_WaitBusy();
}

/* Program a full 256-byte page into external SPI flash. */
void W25Q64_PageWrite(const uint8_t *write_buffer, uint16_t page_num)
{
    uint32_t address;

    if (write_buffer == NULL)
    {
        return;
    }

    address = (uint32_t)page_num * W25Q64_PAGE_SIZE;

    W25Q64_WaitBusy();
    W25Q64_EnableWrite();

    CS_ENABLE;
    W25Q64_SendCommandAddress(W25Q64_CMD_PAGE_PROGRAM, address);
    W25Q64_WriteBytes(write_buffer, W25Q64_PAGE_SIZE);
    CS_DISABLE;

    W25Q64_WaitBusy();
}

/* Read a byte range from external SPI flash into caller-provided storage. */
void W25Q64_Read(uint8_t *read_buffer, uint32_t address, uint16_t len)
{
    if ((read_buffer == NULL) || (len == 0U))
    {
        return;
    }

    W25Q64_WaitBusy();

    CS_ENABLE;
    W25Q64_SendCommandAddress(W25Q64_CMD_READ_DATA, address);
    W25Q64_ReadBytes(read_buffer, len);
    CS_DISABLE;
}
