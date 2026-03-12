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

/*
 * 功能: 重置 YMODEM 会话上下文并恢复到空闲状态。
 * 参数: 无。
 * 返回: 无。
 */
void BootYModem_Reset(void)
{
    memset(&s_ym, 0, sizeof(s_ym));
    s_ym.stage = YM_STAGE_IDLE;
}

/*
 * 功能: 根据配置启动 YMODEM 接收流程，并向发送端请求 CRC 模式。
 * 参数: config - 协议启动配置参数。
 * 返回: 无。
 */
void BootYModem_Start(const BootYModemConfig *config)
{
    uint32_t now;

    if (config == 0)
    {
        return;
    }

    /* 先清空旧会话状态，再切换到等待文件头阶段。 */
    BootYModem_Reset();
    s_ym.active = 1U;
    s_ym.stage = YM_STAGE_WAIT_FILE_HEADER;
    s_ym.expected_block = 0U;
    now = HAL_GetTick();
    s_ym.last_activity_tick = now;
    s_ym.last_poll_tick = now;
    YmWriterInit(&s_ym.writer, config->target, config->block_num);
    /* 用字符 C 请求发送端以 CRC 模式发送 YMODEM 首包。 */
    YmSendByte((uint8_t)YM_CRC_REQ);
}

/*
 * 功能: 把新收到的串口数据追加到缓冲区，并驱动 YMODEM 状态机解析。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
void BootYModem_ProcessBytes(const uint8_t *data, uint16_t len)
{
    if ((s_ym.active == 0U) || (data == 0) || (len == 0U))
    {
        return;
    }

    if ((uint32_t)s_ym.rx_count + (uint32_t)len > BOOT_PROTO_RX_BUF_SIZE)
    {
        /* 接收缓存溢出时直接终止会话，避免后续包边界彻底错乱。 */
        YmAbort("YMODEM receive buffer overflow.\r\n");
        return;
    }

    /* 先把当前串口片段拼接到协议缓存，再驱动状态机消费。 */
    memcpy(&g_boot_proto_rx_buf[s_ym.rx_count], data, len);
    s_ym.rx_count = (uint16_t)(s_ym.rx_count + len);
    s_ym.last_activity_tick = HAL_GetTick();
    YmService();
}

/*
 * 功能: 处理 YMODEM 握手超时和最终头等待超时。
 * 参数: 无。
 * 返回: 无。
 */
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
        /* 文件头迟迟未到时周期性重发字符 C，保持握手。 */
        s_ym.last_poll_tick = now;
        YmSendByte((uint8_t)YM_CRC_REQ);
    }

    if ((s_ym.stage == YM_STAGE_WAIT_FINAL_HEADER) &&
        ((uint32_t)(now - s_ym.final_wait_tick) >= YM_FINAL_HEADER_TIMEOUT_MS))
    {
        /* 末尾空文件头超时未到时，按单文件会话直接收尾。 */
        YmFinish();
    }
}

/*
 * 功能: 返回 YMODEM 是否正在占用当前串口接收流。
 * 参数: 无。
 * 返回: 1 表示 YMODEM 正在接收，0 表示当前空闲。
 */
uint8_t BootYModem_IsActive(void)
{
    return s_ym.active;
}

/*
 * 功能: 读取并清除 YMODEM 传输完成标志。
 * 参数: 无。
 * 返回: 传输完成标志的当前值。
 */
uint8_t BootYModem_TakeCompletionFlag(void)
{
    uint8_t pending;

    pending = s_ym.completion_pending;
    s_ym.completion_pending = 0U;
    return pending;
}

/*
 * 功能: 用户主动中止 YMODEM 传输，并回到 Bootloader 菜单。
 * 参数: 无。
 * 返回: 无。
 */
void BootYModem_Abort(void)
{
    if (s_ym.active == 0U)
    {
        return;
    }

    YmSendByte(YM_CAN);
    YmSendByte(YM_CAN);
    BootYModem_Reset();
    s_ym.completion_pending = 1U;
    printf("YMODEM transfer aborted by user.\r\n");
}

/*
 * 功能: 从接收缓冲区持续提取完整的 YMODEM 帧并分发处理。
 * 参数: 无。
 * 返回: 无。
 */
static void YmService(void)
{
    YmPacket packet;
    YmParseStatus status;

    while ((s_ym.active != 0U) && (s_ym.rx_count != 0U))
    {
        /* 先处理取消字符和 EOT 这类控制流，再尝试解析普通数据包。 */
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
            /* 当前包校验失败时回 NAK，并丢弃已知长度的错误数据。 */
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

/*
 * 功能: 向发送端输出一个 YMODEM 控制字节。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 * 返回: 无。
 */
static void YmSendByte(uint8_t data)
{
    HAL_UART_Transmit(&huart1, &data, 1U, 0xFFFFU);
}

/*
 * 功能: 丢弃已经消费的 YMODEM 接收数据。
 * 参数: len - 数据长度，单位为字节。
 * 返回: 无。
 */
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

/*
 * 功能: 在缓冲区中尝试解析一个完整的 YMODEM 数据包。
 * 参数: packet - 函数输入参数。
 * 返回: 数据包解析状态。
 */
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

    /* 通过包头字节区分 128 字节包和 1 KiB 包。 */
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

    /* YMODEM 包号与反码之和必须为 0xFF，然后再校验包尾 CRC。 */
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

/*
 * 功能: 从 YMODEM 文件头中解析十进制文件大小字段。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 *       size - 本次 DMA 接收到的字节数。
 * 返回: 1 表示解析成功，0 表示格式不合法。
 */
static uint8_t YmParseFileSize(const uint8_t *data, uint16_t len, uint32_t *size)
{
    uint16_t index;
    uint32_t value;
    uint8_t found_digit;

    /* 先跳过文件名字段，定位文件大小字符串的起始位置。 */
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
        /* 仅接受十进制数字和分隔空字符，其他字符一律判错。 */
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

/*
 * 功能: 根据当前 YMODEM 阶段把数据包交给对应处理函数。
 * 参数: packet - 函数输入参数。
 * 返回: 无。
 */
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

/*
 * 功能: 处理首个文件头包，并切换到数据接收阶段。
 * 参数: packet - 函数输入参数。
 * 返回: 无。
 */
static void YmHandleFileHeader(const YmPacket *packet)
{
    uint32_t file_size;

    file_size = 0U;

    /* 文件头必须使用块号 0，错序时直接要求重发。 */
    if (packet->seq != 0U)
    {
        YmSendByte(YM_NAK);
        return;
    }

    /* 空文件头表示发送端没有更多文件，本工程按单文件流程直接结束。 */
    if (packet->data[0] == 0U)
    {
        YmSendByte(YM_ACK);
        YmFinish();
        return;
    }

    /* 解析文件大小并重置计数器，准备接收真正的数据块。 */
    s_ym.file_size_valid = YmParseFileSize(packet->data, packet->data_len, &file_size);
    s_ym.file_size = file_size;
    s_ym.received_size = 0U;
    s_ym.expected_block = 1U;
    s_ym.eot_count = 0U;
    s_ym.stage = YM_STAGE_WAIT_DATA;

    /* 首包确认后再发一个字符 C，通知发送端继续传输数据块。 */
    YmSendByte(YM_ACK);
    YmSendByte((uint8_t)YM_CRC_REQ);
}

/*
 * 功能: 处理普通数据包并把有效载荷写入目标介质。
 * 参数: packet - 函数输入参数。
 * 返回: 无。
 */
static void YmHandleDataPacket(const YmPacket *packet)
{
    uint32_t remaining;
    uint16_t valid_len;

    /* 重复包只回 ACK，不重复写入；错序包则回 NAK 请求重传。 */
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

    /* 如果首包给出了文件长度，就裁掉尾包中的填充字节。 */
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
        /* 把有效载荷交给页写入器，内部会按页缓存并自动刷写。 */
        YmWriterAppend(&s_ym.writer, packet->data, valid_len);
        s_ym.received_size += valid_len;
    }

    s_ym.expected_block++;
    s_ym.eot_count = 0U;
    YmSendByte(YM_ACK);
}

/*
 * 功能: 处理 YMODEM 结束阶段的空文件头包。
 * 参数: packet - 函数输入参数。
 * 返回: 无。
 */
static void YmHandleFinalHeader(const YmPacket *packet)
{
    /* 结束阶段的空文件头同样必须使用块号 0。 */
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

/*
 * 功能: 处理 YMODEM 的双阶段 EOT 收尾握手。
 * 参数: 无。
 * 返回: 无。
 */
static void YmHandleEot(void)
{
    /* 先消费掉单字节 EOT，再根据当前阶段决定是否进入收尾握手。 */
    YmDiscard(1U);

    if (s_ym.stage != YM_STAGE_WAIT_DATA)
    {
        return;
    }

    if (s_ym.eot_count == 0U)
    {
        /* 第一次 EOT 按协议回复 NAK，要求发送端再发一次确认收尾。 */
        s_ym.eot_count = 1U;
        YmSendByte(YM_NAK);
        return;
    }

    s_ym.eot_count = 0U;
    s_ym.stage = YM_STAGE_WAIT_FINAL_HEADER;
    s_ym.final_wait_tick = HAL_GetTick();
    /* 第二次 EOT 后回复 ACK 和字符 C，等待结束阶段的空文件头。 */
    YmSendByte(YM_ACK);
    YmSendByte((uint8_t)YM_CRC_REQ);
}

/*
 * 功能: 中止当前 YMODEM 会话，并向发送端回送取消字符。
 * 参数: message - 提示信息或错误信息字符串。
 * 返回: 无。
 */
static void YmAbort(const char *message)
{
    /* 连续发送两个 CAN，明确通知发送端终止本次会话。 */
    YmSendByte(YM_CAN);
    YmSendByte(YM_CAN);
    if (message != 0)
    {
        HAL_UART_Transmit(&huart1, (uint8_t *)message, (uint16_t)strlen(message), 0xFFFFU);
    }
    BootYModem_Reset();
}

/*
 * 功能: 完成 YMODEM 传输收尾，并按目标类型更新元数据或复位。
 * 参数: 无。
 * 返回: 无。
 */
static void YmFinish(void)
{
    /* 先刷掉最后一页缓存，再根据目标更新元数据或复位。 */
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

/*
 * 功能: 初始化 YMODEM 写入器上下文和页缓存。
 * 参数: writer - 协议写入器上下文。
 *       target - 目标存储区域类型。
 *       block_num - 外部 Flash 块号。
 * 返回: 无。
 */
static void YmWriterInit(YmWriter *writer, BootYModemTarget target, uint8_t block_num)
{
    memset(writer, 0, sizeof(*writer));
    writer->target = target;
    writer->block_num = block_num;
    YmWriterResetPage(writer);
}

/*
 * 功能: 在首次写入前擦除目标存储区域并准备元数据。
 * 参数: writer - 协议写入器上下文。
 * 返回: 无。
 */
static void YmWriterPrepare(YmWriter *writer)
{
    if (writer->prepared != 0U)
    {
        return;
    }

    /* 首次刷写前只做一次目标擦除，避免重复擦掉已接收数据。 */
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

/*
 * 功能: 把页缓存重置为擦除态。
 * 参数: writer - 协议写入器上下文。
 * 返回: 无。
 */
static void YmWriterResetPage(YmWriter *writer)
{
    writer->page_len = 0U;
    memset(BOOT_PROTO_PAGE_BUF, 0xFF, BOOT_PROTO_PAGE_BUF_SIZE);
}

/*
 * 功能: 把当前页缓存刷写到内部 Flash 或 W25Q64。
 * 参数: writer - 协议写入器上下文。
 *       valid_len - 当前页缓存中的有效数据长度。
 * 返回: 无。
 */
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
        /* 内部 Flash 写入要求 4 字节对齐，不足部分补 0xFF。 */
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
        /* 外部 Flash 以 256 字节页写入，因此按页补齐并逐页编程。 */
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

/*
 * 功能: 把接收到的数据追加到页缓存，必要时自动刷写。
 * 参数: writer - 协议写入器上下文。
 *       data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void YmWriterAppend(YmWriter *writer, const uint8_t *data, uint16_t len)
{
    uint16_t copy_len;
    uint16_t free_len;

    while (len != 0U)
    {
        /* 先尽量填满当前页缓存，写满后再统一刷到目标介质。 */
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

/*
 * 功能: 处理最后不足一页的数据，并保存外部 Flash 镜像长度。
 * 参数: writer - 协议写入器上下文。
 * 返回: 无。
 */
static void YmWriterFinalize(YmWriter *writer)
{
    if (writer->page_len != 0U)
    {
        /* 收尾阶段把最后不足一页的残留数据补齐后刷写。 */
        YmWriterFlush(writer, writer->page_len);
    }
}
