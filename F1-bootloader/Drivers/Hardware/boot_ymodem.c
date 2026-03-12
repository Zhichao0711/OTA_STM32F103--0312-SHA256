#include "boot_ymodem.h"

#include "AT24C02.h"
#include "boot_crc.h"
#include "boot_proto_buffer.h"
#include "driver_timer.h"
#include "fmc.h"
#include "main.h"
#include "string.h"
#include "usart.h"
#include "w25q64.h"

#include <stdio.h>

#define YM_POLL_INTERVAL_MS           1000U
#define YM_FINAL_HEADER_TIMEOUT_MS    500U
#define YM_SOH                        0x01U
#define YM_STX                        0x02U
#define YM_EOT                        0x04U
#define YM_ACK                        0x06U
#define YM_NAK                        0x15U
#define YM_CAN                        0x18U
#define YM_CRC_REQ                    'C'
#define YM_DATA_LEN_128               128U
#define YM_DATA_LEN_1K                1024U
#define YM_PACKET_PREFIX_LEN          3U
#define YM_PACKET_CRC_LEN             2U
#define YM_W25Q64_PAGE_SIZE           256U
#define YM_W25Q64_BLOCK_SIZE          (64U * 1024U)

typedef enum
{
    YM_STAGE_IDLE = 0U,
    YM_STAGE_WAIT_FILE_HEADER,
    YM_STAGE_WAIT_DATA,
    YM_STAGE_WAIT_FINAL_HEADER
} YmStage;

typedef enum
{
    YM_PARSE_OK = 0U,
    YM_PARSE_NEED_MORE,
    YM_PARSE_ERROR
} YmParseStatus;

typedef struct
{
    uint8_t seq;
    uint16_t data_len;
    uint16_t consumed;
    const uint8_t *data;
} YmPacket;

typedef struct
{
    uint16_t page_len;
    uint32_t total_len;
    BootYModemTarget target;
    uint8_t block_num;
    uint8_t prepared;
} YmWriter;

typedef struct
{
    uint8_t active;
    uint8_t completion_pending;
    uint8_t eot_count;
    uint8_t expected_block;
    uint8_t file_size_valid;
    YmStage stage;
    uint16_t rx_count;
    uint32_t file_size;
    uint32_t received_size;
    uint32_t last_activity_tick;
    uint32_t last_poll_tick;
    uint32_t final_wait_tick;
    YmWriter writer;
} YmContext;

static YmContext s_ym;

static void YmService(void);
static void YmSendByte(uint8_t data);
static void YmDiscard(uint16_t len);
static YmParseStatus YmTryConsumePacket(YmPacket *packet);
static uint8_t YmParseFileSize(const uint8_t *data, uint16_t len, uint32_t *size);
static void YmHandlePacket(const YmPacket *packet);
static void YmHandleFileHeader(const YmPacket *packet);
static void YmHandleDataPacket(const YmPacket *packet);
static void YmHandleFinalHeader(const YmPacket *packet);
static void YmHandleEot(void);
static void YmAbort(const char *message);
static void YmFinish(void);
static void YmWriterInit(YmWriter *writer, BootYModemTarget target, uint8_t block_num);
static void YmWriterPrepare(YmWriter *writer);
static void YmWriterResetPage(YmWriter *writer);
static void YmWriterFlush(YmWriter *writer, uint16_t valid_len);
static void YmWriterAppend(YmWriter *writer, const uint8_t *data, uint16_t len);
static void YmWriterFinalize(YmWriter *writer);

/* Reset the full YMODEM session context to its idle state. */
void BootYModem_Reset(void)
{
    memset(&s_ym, 0, sizeof(s_ym));
    s_ym.stage = YM_STAGE_IDLE;
}

/* Arm the YMODEM receiver and request CRC mode from the sender. */
void BootYModem_Start(const BootYModemConfig *config)
{
    uint32_t now;

    if (config == 0)
    {
        return;
    }

    BootYModem_Reset();
    s_ym.active = 1U;
    s_ym.stage = YM_STAGE_WAIT_FILE_HEADER;
    s_ym.expected_block = 0U;
    now = HAL_GetTick();
    s_ym.last_activity_tick = now;
    s_ym.last_poll_tick = now;
    YmWriterInit(&s_ym.writer, config->target, config->block_num);
    YmSendByte((uint8_t)YM_CRC_REQ);
}

/* Append new UART bytes and drive the YMODEM state machine forward. */
void BootYModem_ProcessBytes(const uint8_t *data, uint16_t len)
{
    if ((s_ym.active == 0U) || (data == 0) || (len == 0U))
    {
        return;
    }

    if ((uint32_t)s_ym.rx_count + (uint32_t)len > BOOT_PROTO_RX_BUF_SIZE)
    {
        YmAbort("YMODEM receive buffer overflow.\r\n");
        return;
    }

    memcpy(&g_boot_proto_rx_buf[s_ym.rx_count], data, len);
    s_ym.rx_count = (uint16_t)(s_ym.rx_count + len);
    s_ym.last_activity_tick = HAL_GetTick();
    YmService();
}

/* Handle protocol timeouts and resend handshake bytes when required. */
void BootYModem_Poll(void)
{
    uint32_t now;

    if (s_ym.active == 0U)
    {
        return;
    }

    now = HAL_GetTick();

    if ((s_ym.stage == YM_STAGE_WAIT_FILE_HEADER) &&
        ((uint32_t)(now - s_ym.last_poll_tick) >= YM_POLL_INTERVAL_MS))
    {
        s_ym.last_poll_tick = now;
        YmSendByte((uint8_t)YM_CRC_REQ);
    }

    if ((s_ym.stage == YM_STAGE_WAIT_FINAL_HEADER) &&
        ((uint32_t)(now - s_ym.final_wait_tick) >= YM_FINAL_HEADER_TIMEOUT_MS))
    {
        YmFinish();
    }
}

/* Report whether YMODEM currently owns the UART receive stream. */
uint8_t BootYModem_IsActive(void)
{
    return s_ym.active;
}

/* Return and clear the completion flag consumed by the bootloader menu. */
uint8_t BootYModem_TakeCompletionFlag(void)
{
    uint8_t pending;

    pending = s_ym.completion_pending;
    s_ym.completion_pending = 0U;
    return pending;
}

/* Consume as many complete YMODEM frames as possible from the RX buffer. */
static void YmService(void)
{
    YmPacket packet;
    YmParseStatus status;

    while ((s_ym.active != 0U) && (s_ym.rx_count != 0U))
    {
        if ((s_ym.rx_count >= 2U) &&
            (g_boot_proto_rx_buf[0] == YM_CAN) &&
            (g_boot_proto_rx_buf[1] == YM_CAN))
        {
            YmAbort("YMODEM transfer canceled.\r\n");
            return;
        }

        if (g_boot_proto_rx_buf[0] == YM_EOT)
        {
            YmHandleEot();
            continue;
        }

        status = YmTryConsumePacket(&packet);
        if (status == YM_PARSE_NEED_MORE)
        {
            break;
        }

        if (status == YM_PARSE_ERROR)
        {
            YmSendByte(YM_NAK);
            if (packet.consumed == 0U)
            {
                YmDiscard(1U);
            }
            else
            {
                YmDiscard(packet.consumed);
            }
            continue;
        }

        YmHandlePacket(&packet);
        YmDiscard(packet.consumed);
    }
}

/* Send one protocol control byte on USART1. */
static void YmSendByte(uint8_t data)
{
    HAL_UART_Transmit(&huart1, &data, 1U, 0xFFFFU);
}

/* Drop bytes that were already parsed from the shared protocol RX buffer. */
static void YmDiscard(uint16_t len)
{
    if (len >= s_ym.rx_count)
    {
        s_ym.rx_count = 0U;
        return;
    }

    memmove(g_boot_proto_rx_buf, &g_boot_proto_rx_buf[len], s_ym.rx_count - len);
    s_ym.rx_count = (uint16_t)(s_ym.rx_count - len);
}

/* Parse one SOH/STX packet when enough bytes are already buffered. */
static YmParseStatus YmTryConsumePacket(YmPacket *packet)
{
    uint16_t data_len;
    uint16_t total_len;
    uint16_t crc_rx;
    uint16_t crc_calc;
    uint8_t start_byte;

    memset(packet, 0, sizeof(*packet));

    if (s_ym.rx_count == 0U)
    {
        return YM_PARSE_NEED_MORE;
    }

    start_byte = g_boot_proto_rx_buf[0];
    if (start_byte == YM_SOH)
    {
        data_len = YM_DATA_LEN_128;
    }
    else if (start_byte == YM_STX)
    {
        data_len = YM_DATA_LEN_1K;
    }
    else
    {
        packet->consumed = 1U;
        return YM_PARSE_ERROR;
    }

    total_len = (uint16_t)(YM_PACKET_PREFIX_LEN + data_len + YM_PACKET_CRC_LEN);
    packet->consumed = total_len;

    if (s_ym.rx_count < total_len)
    {
        return YM_PARSE_NEED_MORE;
    }

    if ((uint8_t)(g_boot_proto_rx_buf[1] + g_boot_proto_rx_buf[2]) != 0xFFU)
    {
        return YM_PARSE_ERROR;
    }

    crc_rx = (uint16_t)((uint16_t)g_boot_proto_rx_buf[3U + data_len] << 8) |
             g_boot_proto_rx_buf[4U + data_len];
    crc_calc = BootCrc16CcittCompute(&g_boot_proto_rx_buf[3], data_len);
    if (crc_calc != crc_rx)
    {
        return YM_PARSE_ERROR;
    }

    packet->seq = g_boot_proto_rx_buf[1];
    packet->data_len = data_len;
    packet->data = &g_boot_proto_rx_buf[3];
    return YM_PARSE_OK;
}

/* Extract the decimal file size field from the initial YMODEM header packet. */
static uint8_t YmParseFileSize(const uint8_t *data, uint16_t len, uint32_t *size)
{
    uint16_t index;
    uint32_t value;
    uint8_t found_digit;

    index = 0U;
    while ((index < len) && (data[index] != 0U))
    {
        index++;
    }

    if (index >= len)
    {
        return 0U;
    }

    index++;
    value = 0U;
    found_digit = 0U;

    while (index < len)
    {
        if ((data[index] >= '0') && (data[index] <= '9'))
        {
            value = value * 10U + (uint32_t)(data[index] - '0');
            found_digit = 1U;
        }
        else if ((data[index] == 0U) || (data[index] == ' '))
        {
            break;
        }
        else
        {
            return 0U;
        }
        index++;
    }

    if (found_digit == 0U)
    {
        return 0U;
    }

    *size = value;
    return 1U;
}

/* Route a parsed packet into the handler for the current YMODEM stage. */
static void YmHandlePacket(const YmPacket *packet)
{
    if (s_ym.stage == YM_STAGE_WAIT_FILE_HEADER)
    {
        YmHandleFileHeader(packet);
    }
    else if (s_ym.stage == YM_STAGE_WAIT_DATA)
    {
        YmHandleDataPacket(packet);
    }
    else if (s_ym.stage == YM_STAGE_WAIT_FINAL_HEADER)
    {
        YmHandleFinalHeader(packet);
    }
}

/* Accept the first metadata packet and switch into data reception. */
static void YmHandleFileHeader(const YmPacket *packet)
{
    uint32_t file_size;

    file_size = 0U;

    if (packet->seq != 0U)
    {
        YmSendByte(YM_NAK);
        return;
    }

    if (packet->data[0] == 0U)
    {
        YmSendByte(YM_ACK);
        YmFinish();
        return;
    }

    s_ym.file_size_valid = YmParseFileSize(packet->data, packet->data_len, &file_size);
    s_ym.file_size = file_size;
    s_ym.received_size = 0U;
    s_ym.expected_block = 1U;
    s_ym.eot_count = 0U;
    s_ym.stage = YM_STAGE_WAIT_DATA;

    YmSendByte(YM_ACK);
    YmSendByte((uint8_t)YM_CRC_REQ);
}

/* Commit one data packet into the page writer and acknowledge it. */
static void YmHandleDataPacket(const YmPacket *packet)
{
    uint32_t remaining;
    uint16_t valid_len;

    if (packet->seq == (uint8_t)(s_ym.expected_block - 1U))
    {
        YmSendByte(YM_ACK);
        return;
    }

    if (packet->seq != s_ym.expected_block)
    {
        YmSendByte(YM_NAK);
        return;
    }

    valid_len = packet->data_len;
    if (s_ym.file_size_valid != 0U)
    {
        if (s_ym.received_size >= s_ym.file_size)
        {
            valid_len = 0U;
        }
        else
        {
            remaining = s_ym.file_size - s_ym.received_size;
            if (remaining < valid_len)
            {
                valid_len = (uint16_t)remaining;
            }
        }
    }

    if (valid_len != 0U)
    {
        YmWriterAppend(&s_ym.writer, packet->data, valid_len);
        s_ym.received_size += valid_len;
    }

    s_ym.expected_block++;
    s_ym.eot_count = 0U;
    YmSendByte(YM_ACK);
}

/* Handle the empty trailing header that terminates a YMODEM session. */
static void YmHandleFinalHeader(const YmPacket *packet)
{
    if (packet->seq != 0U)
    {
        YmSendByte(YM_NAK);
        return;
    }

    if (packet->data[0] != 0U)
    {
        YmAbort("YMODEM multi-file batch is not supported.\r\n");
        return;
    }

    YmSendByte(YM_ACK);
    YmFinish();
}

/* Handle the two-step YMODEM EOT handshake. */
static void YmHandleEot(void)
{
    YmDiscard(1U);

    if (s_ym.stage != YM_STAGE_WAIT_DATA)
    {
        return;
    }

    if (s_ym.eot_count == 0U)
    {
        s_ym.eot_count = 1U;
        YmSendByte(YM_NAK);
        return;
    }

    s_ym.eot_count = 0U;
    s_ym.stage = YM_STAGE_WAIT_FINAL_HEADER;
    s_ym.final_wait_tick = HAL_GetTick();
    YmSendByte(YM_ACK);
    YmSendByte((uint8_t)YM_CRC_REQ);
}

/* Cancel the active YMODEM transfer and optionally report why. */
static void YmAbort(const char *message)
{
    YmSendByte(YM_CAN);
    YmSendByte(YM_CAN);
    if (message != 0)
    {
        HAL_UART_Transmit(&huart1, (uint8_t *)message, (uint16_t)strlen(message), 0xFFFFU);
    }
    BootYModem_Reset();
}

/* Finalize the transfer, persist metadata, and reset the board if needed. */
static void YmFinish(void)
{
    YmWriterFinalize(&s_ym.writer);

    if (s_ym.writer.target == BOOT_YMODEM_TARGET_W25Q64)
    {
        OTA_Info.Firelen[s_ym.writer.block_num] = s_ym.writer.total_len;
        AT24C02_WriteOTAInfo();
        printf("YMODEM write to W25Q64 block %u completed.\r\n", s_ym.writer.block_num);
        s_ym.completion_pending = 1U;
        s_ym.active = 0U;
        s_ym.stage = YM_STAGE_IDLE;
        return;
    }

    printf("YMODEM write to APP A completed.\r\n");
    s_ym.active = 0U;
    s_ym.stage = YM_STAGE_IDLE;
    mdelay(100U);
    NVIC_SystemReset();
}

/* Prepare the page writer used by both APP A and W25Q64 targets. */
static void YmWriterInit(YmWriter *writer, BootYModemTarget target, uint8_t block_num)
{
    memset(writer, 0, sizeof(*writer));
    writer->target = target;
    writer->block_num = block_num;
    YmWriterResetPage(writer);
}

/* Erase the destination storage on the first write of the session. */
static void YmWriterPrepare(YmWriter *writer)
{
    if (writer->prepared != 0U)
    {
        return;
    }

    if (writer->target == BOOT_YMODEM_TARGET_APP_A)
    {
        ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);
    }
    else
    {
        OTA_Info.Firelen[writer->block_num] = 0U;
        W25Q64_Erase64K(writer->block_num);
    }

    writer->prepared = 1U;
}

/* Reset the scratch page buffer back to the erased pattern. */
static void YmWriterResetPage(YmWriter *writer)
{
    writer->page_len = 0U;
    memset(BOOT_PROTO_PAGE_BUF, 0xFF, BOOT_PROTO_PAGE_BUF_SIZE);
}

/* Flush the staged page buffer into internal flash or external SPI flash. */
static void YmWriterFlush(YmWriter *writer, uint16_t valid_len)
{
    uint16_t aligned_len;
    uint16_t page_count;
    uint16_t page_index;
    uint16_t base_page;

    if (valid_len == 0U)
    {
        YmWriterResetPage(writer);
        return;
    }

    YmWriterPrepare(writer);

    if (writer->target == BOOT_YMODEM_TARGET_APP_A)
    {
        aligned_len = (uint16_t)((valid_len + 3U) & (~3U));
        if (aligned_len > valid_len)
        {
            memset(&BOOT_PROTO_PAGE_BUF[valid_len], 0xFF, aligned_len - valid_len);
        }

        ST32F1_WriteFlash(ST32F1_A_START_ADDR + writer->total_len,
                          (uint32_t *)BOOT_PROTO_PAGE_BUF,
                          aligned_len);
    }
    else
    {
        page_count = (uint16_t)((valid_len + YM_W25Q64_PAGE_SIZE - 1U) / YM_W25Q64_PAGE_SIZE);
        aligned_len = (uint16_t)(page_count * YM_W25Q64_PAGE_SIZE);
        if (aligned_len > valid_len)
        {
            memset(&BOOT_PROTO_PAGE_BUF[valid_len], 0xFF, aligned_len - valid_len);
        }

        base_page = (uint16_t)(writer->block_num * (YM_W25Q64_BLOCK_SIZE / YM_W25Q64_PAGE_SIZE) +
                               writer->total_len / YM_W25Q64_PAGE_SIZE);
        for (page_index = 0U; page_index < page_count; page_index++)
        {
            W25Q64_PageWrite(&BOOT_PROTO_PAGE_BUF[page_index * YM_W25Q64_PAGE_SIZE],
                             (uint16_t)(base_page + page_index));
        }
    }

    writer->total_len += valid_len;
    YmWriterResetPage(writer);
}

/* Append incoming bytes into the page buffer and flush when it fills up. */
static void YmWriterAppend(YmWriter *writer, const uint8_t *data, uint16_t len)
{
    uint16_t copy_len;
    uint16_t free_len;

    while (len != 0U)
    {
        free_len = (uint16_t)(BOOT_PROTO_PAGE_BUF_SIZE - writer->page_len);
        copy_len = (len < free_len) ? len : free_len;
        memcpy(&BOOT_PROTO_PAGE_BUF[writer->page_len], data, copy_len);
        writer->page_len = (uint16_t)(writer->page_len + copy_len);
        data += copy_len;
        len = (uint16_t)(len - copy_len);

        if (writer->page_len == BOOT_PROTO_PAGE_BUF_SIZE)
        {
            YmWriterFlush(writer, writer->page_len);
        }
    }
}

/* Write the final partial page, if any buffered bytes are still pending. */
static void YmWriterFinalize(YmWriter *writer)
{
    if (writer->page_len != 0U)
    {
        YmWriterFlush(writer, writer->page_len);
    }
}
