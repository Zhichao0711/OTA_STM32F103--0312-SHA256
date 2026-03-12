#include "boot_zmodem.h"

#include "AT24C02.h"
#include "boot.h"
#include "boot_crc.h"
#include "boot_proto_buffer.h"
#include "driver_timer.h"
#include "fmc.h"
#include "main.h"
#include "string.h"
#include "stdio.h"
#include "usart.h"
#include "w25q64.h"

#define ZM_POLL_INTERVAL_MS 1000U
#define ZM_EOF_RETRY_INTERVAL_MS 200U
#define ZM_SCOMM_EOF_FIN_THRESHOLD 3U
#define ZM_FINISH_TIMEOUT_MS 3000U
#define ZM_ZPAD             0x2AU
#define ZM_ZDLE             0x18U
#define ZM_ZBIN             'A'
#define ZM_ZHEX             'B'
#define ZM_ZBIN32           'C'
#define ZM_ZRQINIT          0U
#define ZM_ZRINIT           1U
#define ZM_ZSINIT           2U
#define ZM_ZACK             3U
#define ZM_ZFILE            4U
#define ZM_ZNAK             6U
#define ZM_ZABORT           7U
#define ZM_ZFIN             8U
#define ZM_ZRPOS            9U
#define ZM_ZDATA            10U
#define ZM_ZEOF             11U
#define ZM_ZCAN             16U
#define ZM_ZCRCE            'h'
#define ZM_ZCRCG            'i'
#define ZM_ZCRCQ            'j'
#define ZM_ZCRCW            'k'
#define ZM_ZRUB0            'l'
#define ZM_ZRUB1            'm'
#define ZM_ZDLEE            0x58U
#define ZM_ZRINIT_FLAGS     0x00000023UL

typedef enum { ZM_STAGE_IDLE = 0U, ZM_STAGE_WAIT_HEADER, ZM_STAGE_WAIT_ZSINIT_DATA, ZM_STAGE_WAIT_FILE_DATA, ZM_STAGE_WAIT_DATA, ZM_STAGE_WAIT_OO } ZmStage;
typedef enum { ZM_PARSE_OK = 0U, ZM_PARSE_NEED_MORE, ZM_PARSE_ERROR } ZmParseStatus;

typedef struct { uint8_t type; uint8_t crc32; uint32_t position; uint16_t consumed; } ZmHeader;
typedef struct { uint8_t frame_end; uint8_t crc32; uint16_t data_len; uint16_t consumed; } ZmSubpacket;
typedef struct { uint16_t page_len; uint32_t total_len; BootZModemTarget target; uint8_t block_num; uint8_t prepared; } ZmWriter;
typedef struct { uint8_t active; uint8_t completion_pending; uint8_t file_completed; uint8_t oo_count; uint8_t subpacket_crc32; ZmStage stage; uint8_t block_num; uint16_t rx_count; uint16_t eof_count; uint16_t zfin_count; uint16_t tx_zrinit_count; uint16_t tx_zrpos_count; uint16_t tx_zfin_count; uint32_t last_activity_tick; uint32_t last_handshake_tick; ZmWriter writer; BootZModemTarget target; } ZmContext;

static ZmContext s_zm;
static char s_zm_trace[192];
static uint16_t s_zm_trace_len;

/*
 * 功能: 获取当前已经接收的逻辑文件长度，包含尚未刷盘的页缓存数据。
 * 参数: writer - 协议写入器上下文。
 * 返回: 当前逻辑接收偏移。
 */
static uint32_t ZmWriterCurrentPos(const ZmWriter *writer)
{
    return writer->total_len + writer->page_len;
}

/*
 * 功能: 清空本次 ZMODEM 会话的调试跟踪摘要。
 * 参数: 无。
 * 返回: 无。
 */
static void ZmTraceReset(void)
{
    s_zm_trace[0] = '\0';
    s_zm_trace_len = 0U;
}

/*
 * 功能: 追加一段简短的 ZMODEM 跟踪文本。
 * 参数: text - 待追加的调试摘要文本。
 * 返回: 无。
 */
static void ZmTraceAppend(const char *text)
{
    uint16_t len;

    if (text == 0)
    {
        return;
    }

    len = (uint16_t)strlen(text);
    if ((len == 0U) || (s_zm_trace_len >= (uint16_t)(sizeof(s_zm_trace) - 1U)))
    {
        return;
    }

    if ((uint16_t)(s_zm_trace_len + len) >= (uint16_t)sizeof(s_zm_trace))
    {
        len = (uint16_t)((uint16_t)sizeof(s_zm_trace) - s_zm_trace_len - 1U);
    }

    memcpy(&s_zm_trace[s_zm_trace_len], text, len);
    s_zm_trace_len = (uint16_t)(s_zm_trace_len + len);
    s_zm_trace[s_zm_trace_len] = '\0';
}

/*
 * 功能: 记录收到的 ZMODEM 头帧类型和位置字段。
 * 参数: type - 头帧类型。
 *       position - 头帧携带的位置值。
 * 返回: 无。
 */
static void ZmTraceHeader(uint8_t type, uint32_t position)
{
    char item[24];

    (void)snprintf(item, sizeof(item), "H%u@%lu ", (unsigned int)type, (unsigned long)position);
    ZmTraceAppend(item);
}

/*
 * 功能: 在会话结束后输出本次 ZMODEM 调试跟踪摘要。
 * 参数: prefix - 输出前缀。
 * 返回: 无。
 */
static void ZmTraceDump(const char *prefix)
{
    if ((prefix != 0) && (prefix[0] != '\0'))
    {
        printf("[ZM] %s %s\r\n", prefix, s_zm_trace);
    }
    else
    {
        printf("[ZM] %s\r\n", s_zm_trace);
    }
}

/*
 * 功能: 输出 ZMODEM 关键状态计数摘要，便于定位收尾阶段卡点。
 * 参数: prefix - 输出前缀。
 * 返回: 无。
 */
static void ZmPrintSummary(const char *prefix)
{
    printf("[ZMSTAT] %s stage=%u eof=%u zfin=%u tx_zrinit=%u tx_zrpos=%u tx_zfin=%u total=%lu rx=%u\r\n",
           (prefix != 0) ? prefix : "",
           (unsigned int)s_zm.stage,
           (unsigned int)s_zm.eof_count,
           (unsigned int)s_zm.zfin_count,
           (unsigned int)s_zm.tx_zrinit_count,
           (unsigned int)s_zm.tx_zrpos_count,
           (unsigned int)s_zm.tx_zfin_count,
           (unsigned long)ZmWriterCurrentPos(&s_zm.writer),
           (unsigned int)s_zm.rx_count);
}
static void ZmService(void);
static void ZmSendByte(uint8_t data);
static void ZmSendString(const char *text);
static void ZmSendHexByte(uint8_t value);
static void ZmSendHexHeader(uint8_t type, uint32_t position);
static ZmParseStatus ZmReadEscaped(const uint8_t *buf, uint16_t available, uint16_t *offset, uint8_t *value);
static ZmParseStatus ZmTryConsumeHeader(ZmHeader *header);
static ZmParseStatus ZmTryConsumeSubpacket(ZmSubpacket *subpacket);
static void ZmDiscard(uint16_t len);
static void ZmHandleHeader(const ZmHeader *header);
static void ZmHandleFileInfo(const ZmSubpacket *subpacket);
static void ZmHandleZSInit(const ZmSubpacket *subpacket);
static void ZmHandleData(const ZmSubpacket *subpacket);
static void ZmRequestResume(void);
static void ZmAbort(const char *message);
static void ZmFinish(void);
static void ZmHandleOO(void);
static void ZmWriterInit(ZmWriter *writer, BootZModemTarget target, uint8_t block_num);
static void ZmWriterPrepare(ZmWriter *writer);
static void ZmWriterResetPage(ZmWriter *writer);
static void ZmWriterFlush(ZmWriter *writer, uint16_t valid_len);
static void ZmWriterAppend(ZmWriter *writer, const uint8_t *data, uint16_t len);
static void ZmWriterFinalize(ZmWriter *writer);
static uint32_t ZmWriterCurrentPos(const ZmWriter *writer);
static void ZmTraceReset(void);
static void ZmTraceAppend(const char *text);
static void ZmTraceHeader(uint8_t type, uint32_t position);
static void ZmTraceDump(const char *prefix);
static void ZmPrintSummary(const char *prefix);

/*
 * 功能: 重置 ZMODEM 会话上下文并恢复空闲状态。
 * 参数: 无。
 * 返回: 无。
 */
void BootZModem_Reset(void)
{
    memset(&s_zm, 0, sizeof(s_zm));
    s_zm.stage = ZM_STAGE_IDLE;
    ZmTraceReset();
}

/*
 * 功能: 根据配置启动 ZMODEM 接收流程，并发送初始握手头。
 * 参数: config - 协议启动配置参数。
 * 返回: 无。
 */
void BootZModem_Start(const BootZModemConfig *config)
{
    uint32_t now;
    if (config == 0) { return; }
    /* 先清空旧会话，再回到等待头帧阶段准备重新握手。 */
    BootZModem_Reset();
    s_zm.active = 1U;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    s_zm.target = config->target;
    s_zm.block_num = config->block_num;
    now = HAL_GetTick();
    s_zm.last_activity_tick = now;
    s_zm.last_handshake_tick = now;
    ZmWriterInit(&s_zm.writer, config->target, config->block_num);
    ZmTraceAppend("START ");
    /* 先发送 rz 提示词，再发送 ZRINIT 头声明接收能力。 */
    ZmSendString("rz\r");
    s_zm.tx_zrinit_count++;
    ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS);
}

/*
 * 功能: 追加新收到的串口数据，并驱动 ZMODEM 解析状态机。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
void BootZModem_ProcessBytes(const uint8_t *data, uint16_t len)
{
    if ((s_zm.active == 0U) || (data == 0) || (len == 0U)) { return; }
    /* 缓存不足时直接发 ZRPOS，让发送端从当前已提交位置续传。 */
    if ((uint32_t)s_zm.rx_count + (uint32_t)len > BOOT_PROTO_RX_BUF_SIZE) { ZmRequestResume(); return; }
    /* 把当前串口片段拼接进接收缓冲区，再驱动解析状态机。 */
    memcpy(&g_boot_proto_rx_buf[s_zm.rx_count], data, len);
    s_zm.rx_count = (uint16_t)(s_zm.rx_count + len);
    s_zm.last_activity_tick = HAL_GetTick();
    ZmService();
}

/*
 * 功能: 处理 ZMODEM 的握手重发和结束超时。
 * 参数: 无。
 * 返回: 无。
 */
void BootZModem_Poll(void)
{
    uint32_t now;
    if (s_zm.active == 0U) { return; }
    now = HAL_GetTick();
    if ((s_zm.stage == ZM_STAGE_WAIT_HEADER) &&
        (s_zm.writer.total_len == 0U) &&
        ((uint32_t)(now - s_zm.last_handshake_tick) >= ZM_POLL_INTERVAL_MS))
    {
        /* 文件尚未开始时周期性重发 ZRINIT，维持握手。 */
        s_zm.last_handshake_tick = now;
        ZmTraceAppend("ZRINIT ");
        s_zm.tx_zrinit_count++;
        ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS);
    }
    if ((s_zm.file_completed != 0U) &&
        (s_zm.stage == ZM_STAGE_WAIT_HEADER) &&
        ((uint32_t)(now - s_zm.last_handshake_tick) >= ZM_EOF_RETRY_INTERVAL_MS))
    {
        /* 文件已经收完后独立按固定间隔重发 ZRINIT，不受对端重复发 ZEOF 干扰。 */
        s_zm.last_handshake_tick = now;
        ZmTraceAppend("EOF_WAIT ");
        ZmTraceAppend("ZRINIT ");
        s_zm.tx_zrinit_count++;
        ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS);
    }
    if ((s_zm.stage == ZM_STAGE_WAIT_OO) &&
        ((uint32_t)(now - s_zm.last_activity_tick) >= ZM_FINISH_TIMEOUT_MS)) { ZmTraceAppend("OO_TO "); ZmFinish(); }
}

/*
 * 功能: 返回 ZMODEM 是否正在占用当前串口接收流。
 * 参数: 无。
 * 返回: 1 表示 ZMODEM 正在接收，0 表示当前空闲。
 */
uint8_t BootZModem_IsActive(void) { return s_zm.active; }

/*
 * 功能: 读取并清除 ZMODEM 传输完成标志。
 * 参数: 无。
 * 返回: 传输完成标志的当前值。
 */
uint8_t BootZModem_TakeCompletionFlag(void)
{
    uint8_t pending;
    pending = s_zm.completion_pending;
    s_zm.completion_pending = 0U;
    return pending;
}

/*
 * 功能: 用户主动中止 ZMODEM 传输，并回到 Bootloader 菜单。
 * 参数: 无。
 * 返回: 无。
 */
void BootZModem_Abort(void)
{
    uint8_t index;

    if (s_zm.active == 0U)
    {
        return;
    }

    ZmTraceAppend("USER_ABORT ");
    for (index = 0U; index < 8U; index++)
    {
        ZmSendByte(ZM_ZCAN);
    }

    s_zm.active = 0U;
    s_zm.stage = ZM_STAGE_IDLE;
    s_zm.rx_count = 0U;
    s_zm.file_completed = 0U;
    s_zm.completion_pending = 1U;
    ZmTraceDump("ABORT");
    ZmPrintSummary("ABORT");
    printf("ZMODEM transfer aborted by user.\r\n");
}

/*
 * 功能: 按当前阶段持续解析 ZMODEM 头帧或数据子包。
 * 参数: 无。
 * 返回: 无。
 */
static void ZmService(void)
{
    uint8_t running;
    ZmHeader header;
    ZmSubpacket subpacket;
    ZmParseStatus status;
    running = 1U;
    while ((s_zm.active != 0U) && (running != 0U))
    {
        /* 不同阶段分别解析头帧、控制子包、文件信息子包和数据子包。 */
        switch (s_zm.stage)
        {
            case ZM_STAGE_WAIT_HEADER:
                status = ZmTryConsumeHeader(&header);
                if (status == ZM_PARSE_OK) { ZmHandleHeader(&header); } else { running = 0U; }
                break;
            case ZM_STAGE_WAIT_ZSINIT_DATA:
                status = ZmTryConsumeSubpacket(&subpacket);
                if (status == ZM_PARSE_OK) { ZmHandleZSInit(&subpacket); } else if (status == ZM_PARSE_ERROR) { ZmRequestResume(); running = 0U; } else { running = 0U; }
                break;
            case ZM_STAGE_WAIT_FILE_DATA:
                status = ZmTryConsumeSubpacket(&subpacket);
                if (status == ZM_PARSE_OK) { ZmHandleFileInfo(&subpacket); } else if (status == ZM_PARSE_ERROR) { ZmRequestResume(); running = 0U; } else { running = 0U; }
                break;
            case ZM_STAGE_WAIT_DATA:
                status = ZmTryConsumeSubpacket(&subpacket);
                if (status == ZM_PARSE_OK) { ZmHandleData(&subpacket); } else if (status == ZM_PARSE_ERROR) { ZmRequestResume(); running = 0U; } else { running = 0U; }
                break;
            case ZM_STAGE_WAIT_OO:
                ZmHandleOO();
                running = 0U;
                break;
            default:
                running = 0U;
                break;
        }
    }
}

/*
 * 功能: 通过 USART1 发送一个 ZMODEM 协议字节。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 * 返回: 无。
 */
static void ZmSendByte(uint8_t data) { HAL_UART_Transmit(&huart1, &data, 1U, 0xFFFFU); }

/*
 * 功能: 通过 USART1 发送一个简短的 ZMODEM 协议字符串。
 * 参数: text - 待发送的字符串内容。
 * 返回: 无。
 */
static void ZmSendString(const char *text) { HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)strlen(text), 0xFFFFU); }

/*
 * 功能: 把一个字节编码为两个十六进制字符输出。
 * 参数: value - 待编码或处理的字节值。
 * 返回: 无。
 */
static void ZmSendHexByte(uint8_t value)
{
    static const char lut[] = "0123456789abcdef";
    ZmSendByte((uint8_t)lut[(value >> 4) & 0x0FU]);
    ZmSendByte((uint8_t)lut[value & 0x0FU]);
}

/*
 * 功能: 发送一个带 CRC16 的 ZMODEM 十六进制头帧。
 * 参数: type - 函数输入参数。
 *       position - 函数输入参数。
 * 返回: 无。
 */
static void ZmSendHexHeader(uint8_t type, uint32_t position)
{
    uint8_t bytes[5];
    uint16_t crc;
    /* 头帧正文固定为类型字节加 32 位位置字段。 */
    bytes[0] = type;
    bytes[1] = (uint8_t)(position & 0xFFU);
    bytes[2] = (uint8_t)((position >> 8) & 0xFFU);
    bytes[3] = (uint8_t)((position >> 16) & 0xFFU);
    bytes[4] = (uint8_t)((position >> 24) & 0xFFU);
    crc = BootCrc16CcittCompute(bytes, 5U);
    /* 采用十六进制头格式输出，便于和大多数上位机兼容。 */
    ZmSendByte(ZM_ZPAD); ZmSendByte(ZM_ZPAD); ZmSendByte(ZM_ZDLE); ZmSendByte(ZM_ZHEX);
    ZmSendHexByte(bytes[0]); ZmSendHexByte(bytes[1]); ZmSendHexByte(bytes[2]); ZmSendHexByte(bytes[3]); ZmSendHexByte(bytes[4]);
    ZmSendHexByte((uint8_t)((crc >> 8) & 0xFFU)); ZmSendHexByte((uint8_t)(crc & 0xFFU)); ZmSendByte('\r'); ZmSendByte('\n');
    if ((type != ZM_ZACK) && (type != ZM_ZFIN)) { ZmSendByte(0x11U); }
}

/*
 * 功能: 从字节流中解析一个可能经过 ZDLE 转义的数据字节。
 * 参数: buf - 函数输入参数。
 *       available - 函数输入参数。
 *       offset - 函数输入参数。
 *       value - 待编码或处理的字节值。
 * 返回: 转义字节解析状态。
 */
static ZmParseStatus ZmReadEscaped(const uint8_t *buf, uint16_t available, uint16_t *offset, uint8_t *value)
{
    uint8_t code;
    if (*offset >= available) { return ZM_PARSE_NEED_MORE; }
    /* 普通字节直接返回，遇到 ZDLE 时再按转义规则还原原值。 */
    if (buf[*offset] != ZM_ZDLE) { *value = buf[*offset]; (*offset)++; return ZM_PARSE_OK; }
    if ((uint16_t)(*offset + 1U) >= available) { return ZM_PARSE_NEED_MORE; }
    code = buf[*offset + 1U];
    *offset = (uint16_t)(*offset + 2U);
    if (code == ZM_ZDLEE) { *value = ZM_ZDLE; return ZM_PARSE_OK; }
    if (code == ZM_ZRUB0) { *value = 0x7FU; return ZM_PARSE_OK; }
    if (code == ZM_ZRUB1) { *value = 0xFFU; return ZM_PARSE_OK; }
    if ((code == ZM_ZCRCE) || (code == ZM_ZCRCG) || (code == ZM_ZCRCQ) || (code == ZM_ZCRCW)) { return ZM_PARSE_ERROR; }
    *value = (uint8_t)(code ^ 0x40U);
    return ZM_PARSE_OK;
}

/*
 * 功能: 尝试从接收缓冲区解析一个完整的 ZMODEM 头帧。
 * 参数: header - 已解析的头帧信息。
 * 返回: 头帧解析状态。
 */
static ZmParseStatus ZmTryConsumeHeader(ZmHeader *header)
{
    uint16_t start;
    uint16_t pad;
    uint16_t index;
    uint16_t consumed;
    uint8_t format;
    uint8_t raw[7];
    uint8_t high;
    uint8_t low;
    uint8_t i;
    uint16_t crc_rx;
    uint16_t crc_calc;
    uint32_t crc32_rx;
    uint32_t crc32_calc;
    ZmParseStatus status;
    start = 0U;
    while (start < s_zm.rx_count)
    {
        /* 先在缓冲区中搜索合法的 ZPAD/ZDLE 头前导序列。 */
        if (g_boot_proto_rx_buf[start] != ZM_ZPAD) { start++; continue; }
        pad = start;
        while ((pad < s_zm.rx_count) && (g_boot_proto_rx_buf[pad] == ZM_ZPAD)) { pad++; }
        if ((uint16_t)(pad + 1U) >= s_zm.rx_count) { return ZM_PARSE_NEED_MORE; }
        if (g_boot_proto_rx_buf[pad] != ZM_ZDLE) { start = pad; continue; }
        format = g_boot_proto_rx_buf[pad + 1U];
        if (format == ZM_ZHEX)
        {
            /* 十六进制头使用 ASCII 十六进制编码，每个字节占两个字符。 */
            index = (uint16_t)(pad + 2U);
            if ((uint16_t)(s_zm.rx_count - index) < 14U) { return ZM_PARSE_NEED_MORE; }
            for (i = 0U; i < 7U; i++)
            {
                high = g_boot_proto_rx_buf[index];
                low = g_boot_proto_rx_buf[index + 1U];
                if ((high >= '0') && (high <= '9')) { high = (uint8_t)(high - '0'); }
                else if ((high >= 'a') && (high <= 'f')) { high = (uint8_t)(high - 'a' + 10U); }
                else if ((high >= 'A') && (high <= 'F')) { high = (uint8_t)(high - 'A' + 10U); }
                else { ZmDiscard((uint16_t)(start + 1U)); start = 0U; break; }
                if ((low >= '0') && (low <= '9')) { low = (uint8_t)(low - '0'); }
                else if ((low >= 'a') && (low <= 'f')) { low = (uint8_t)(low - 'a' + 10U); }
                else if ((low >= 'A') && (low <= 'F')) { low = (uint8_t)(low - 'A' + 10U); }
                else { ZmDiscard((uint16_t)(start + 1U)); start = 0U; break; }
                raw[i] = (uint8_t)((high << 4) | low);
                index = (uint16_t)(index + 2U);
            }
            if (i != 7U) { continue; }
            crc_rx = (uint16_t)(((uint16_t)raw[5] << 8) | raw[6]);
            crc_calc = BootCrc16CcittCompute(raw, 5U);
            if (crc_rx != crc_calc) { ZmDiscard((uint16_t)(start + 1U)); start = 0U; continue; }
            header->type = raw[0];
            header->crc32 = 0U;
            header->position = (uint32_t)raw[1] | ((uint32_t)raw[2] << 8) | ((uint32_t)raw[3] << 16) | ((uint32_t)raw[4] << 24);
            consumed = index;
            while ((consumed < s_zm.rx_count) && ((g_boot_proto_rx_buf[consumed] == '\r') || (g_boot_proto_rx_buf[consumed] == '\n') || (g_boot_proto_rx_buf[consumed] == 0x11U) || (g_boot_proto_rx_buf[consumed] == 0x13U))) { consumed++; }
            header->consumed = consumed;
            ZmDiscard(consumed);
            return ZM_PARSE_OK;
        }
        if (format == ZM_ZBIN)
        {
            /* 二进制头通过 ZDLE 转义携带原始 5 字节头体和 CRC16。 */
            index = (uint16_t)(pad + 2U);
            for (i = 0U; i < 7U; i++)
            {
                status = ZmReadEscaped(g_boot_proto_rx_buf, s_zm.rx_count, &index, &raw[i]);
                if (status != ZM_PARSE_OK) { return status; }
            }
            crc_rx = (uint16_t)(((uint16_t)raw[5] << 8) | raw[6]);
            crc_calc = BootCrc16CcittCompute(raw, 5U);
            if (crc_rx != crc_calc) { ZmDiscard((uint16_t)(start + 1U)); start = 0U; continue; }
            header->type = raw[0];
            header->crc32 = 0U;
            header->position = (uint32_t)raw[1] | ((uint32_t)raw[2] << 8) | ((uint32_t)raw[3] << 16) | ((uint32_t)raw[4] << 24);
            header->consumed = index;
            ZmDiscard(header->consumed);
            return ZM_PARSE_OK;
        }
        if (format == ZM_ZBIN32)
        {
            /* ZBIN32 使用 CRC32 校验，兼容一些上位机默认实现。 */
            index = (uint16_t)(pad + 2U);
            for (i = 0U; i < 5U; i++)
            {
                status = ZmReadEscaped(g_boot_proto_rx_buf, s_zm.rx_count, &index, &raw[i]);
                if (status != ZM_PARSE_OK) { return status; }
            }
            crc32_rx = 0UL;
            for (i = 0U; i < 4U; i++)
            {
                uint8_t crc_byte;
                status = ZmReadEscaped(g_boot_proto_rx_buf, s_zm.rx_count, &index, &crc_byte);
                if (status != ZM_PARSE_OK) { return status; }
                crc32_rx |= ((uint32_t)crc_byte << (8U * i));
            }
            crc32_calc = BootCrc32Compute(raw, 5U);
            if ((crc32_rx != crc32_calc) &&
                (__REV(crc32_rx) != crc32_calc)) { ZmDiscard((uint16_t)(start + 1U)); start = 0U; continue; }
            header->type = raw[0];
            header->crc32 = 1U;
            header->position = (uint32_t)raw[1] | ((uint32_t)raw[2] << 8) | ((uint32_t)raw[3] << 16) | ((uint32_t)raw[4] << 24);
            header->consumed = index;
            ZmDiscard(header->consumed);
            return ZM_PARSE_OK;
        }
        start = (uint16_t)(pad + 1U);
    }
    if (s_zm.rx_count > 4U) { ZmDiscard((uint16_t)(s_zm.rx_count - 4U)); }
    return ZM_PARSE_NEED_MORE;
}

/*
 * 功能: 尝试解析一个 ZMODEM 数据子包并校验 CRC。
 * 参数: subpacket - 已解析的数据子包信息。
 * 返回: 数据子包解析状态。
 */
static ZmParseStatus ZmTryConsumeSubpacket(ZmSubpacket *subpacket)
{
    uint16_t offset;
    uint16_t len;
    uint16_t crc_calc;
    uint16_t crc_rx;
    uint8_t byte;
    uint8_t frame_end;
    uint8_t crc_hi;
    uint8_t crc_lo;
    uint8_t crc_bytes[4];
    uint32_t crc32_calc;
    uint32_t crc32_rx;
    uint8_t crc_index;
    ZmParseStatus status;
    offset = 0U; len = 0U; crc_calc = BOOT_CRC16_CCITT_INIT; crc32_calc = BOOT_CRC32_INIT;
    while (offset < s_zm.rx_count)
    {
        /* 子包正文持续累加到临时缓冲区，直到遇到 ZDLE 结尾控制符。 */
        byte = g_boot_proto_rx_buf[offset];
        if (byte != ZM_ZDLE)
        {
            if (len >= BOOT_PROTO_SUB_BUF_SIZE) { return ZM_PARSE_ERROR; }
            g_boot_proto_sub_buf[len++] = byte;
            crc_calc = BootCrc16CcittUpdate(crc_calc, byte);
            crc32_calc = BootCrc32Update(crc32_calc, byte);
            offset++;
            continue;
        }
        if ((uint16_t)(offset + 1U) >= s_zm.rx_count) { return ZM_PARSE_NEED_MORE; }
        frame_end = g_boot_proto_rx_buf[offset + 1U];
        if ((frame_end == ZM_ZCRCE) || (frame_end == ZM_ZCRCG) || (frame_end == ZM_ZCRCQ) || (frame_end == ZM_ZCRCW))
        {
            /* 结尾控制符本身也参与 CRC，随后再读取尾部 CRC 字段。 */
            offset = (uint16_t)(offset + 2U);
            crc_calc = BootCrc16CcittUpdate(crc_calc, frame_end);
            crc32_calc = BootCrc32Update(crc32_calc, frame_end);
            if (s_zm.subpacket_crc32 != 0U)
            {
                for (crc_index = 0U; crc_index < 4U; crc_index++)
                {
                    status = ZmReadEscaped(g_boot_proto_rx_buf, s_zm.rx_count, &offset, &crc_bytes[crc_index]);
                    if (status != ZM_PARSE_OK) { return status; }
                }
                crc32_rx = (uint32_t)crc_bytes[0] |
                           ((uint32_t)crc_bytes[1] << 8) |
                           ((uint32_t)crc_bytes[2] << 16) |
                           ((uint32_t)crc_bytes[3] << 24);
                crc32_calc = BootCrc32Finalize(crc32_calc);
                if ((crc32_rx != crc32_calc) &&
                    (__REV(crc32_rx) != crc32_calc)) { return ZM_PARSE_ERROR; }
            }
            else
            {
                status = ZmReadEscaped(g_boot_proto_rx_buf, s_zm.rx_count, &offset, &crc_hi);
                if (status != ZM_PARSE_OK) { return status; }
                status = ZmReadEscaped(g_boot_proto_rx_buf, s_zm.rx_count, &offset, &crc_lo);
                if (status != ZM_PARSE_OK) { return status; }
                crc_rx = (uint16_t)(((uint16_t)crc_hi << 8) | crc_lo);
                if (crc_rx != crc_calc) { return ZM_PARSE_ERROR; }
            }
            subpacket->frame_end = frame_end;
            subpacket->crc32 = s_zm.subpacket_crc32;
            subpacket->data_len = len;
            subpacket->consumed = offset;
            ZmDiscard(offset);
            return ZM_PARSE_OK;
        }
        status = ZmReadEscaped(g_boot_proto_rx_buf, s_zm.rx_count, &offset, &byte);
        if (status != ZM_PARSE_OK) { return status; }
        if (len >= BOOT_PROTO_SUB_BUF_SIZE) { return ZM_PARSE_ERROR; }
        g_boot_proto_sub_buf[len++] = byte;
        crc_calc = BootCrc16CcittUpdate(crc_calc, byte);
        crc32_calc = BootCrc32Update(crc32_calc, byte);
    }
    return ZM_PARSE_NEED_MORE;
}

/*
 * 功能: 丢弃已经解析完成的 ZMODEM 接收数据。
 * 参数: len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void ZmDiscard(uint16_t len)
{
    if (len >= s_zm.rx_count) { s_zm.rx_count = 0U; return; }
    memmove(g_boot_proto_rx_buf, &g_boot_proto_rx_buf[len], s_zm.rx_count - len);
    s_zm.rx_count = (uint16_t)(s_zm.rx_count - len);
}

/*
 * 功能: 根据头帧类型处理 ZMODEM 会话阶段跳转和响应。
 * 参数: header - 已解析的头帧信息。
 * 返回: 无。
 */
static void ZmHandleHeader(const ZmHeader *header)
{
    /* 按头帧类型驱动阶段跳转，并在需要时回复 ZRPOS/ZACK/ZFIN。 */
    ZmTraceHeader(header->type, header->position);
    switch (header->type)
    {
        case ZM_ZRQINIT: ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS); break;
        case ZM_ZSINIT: s_zm.subpacket_crc32 = header->crc32; s_zm.stage = ZM_STAGE_WAIT_ZSINIT_DATA; break;
        case ZM_ZFILE: s_zm.subpacket_crc32 = header->crc32; s_zm.stage = ZM_STAGE_WAIT_FILE_DATA; break;
        case ZM_ZDATA:
            if (header->position != ZmWriterCurrentPos(&s_zm.writer)) { s_zm.tx_zrpos_count++; ZmSendHexHeader(ZM_ZRPOS, ZmWriterCurrentPos(&s_zm.writer)); }
            else { s_zm.subpacket_crc32 = header->crc32; s_zm.stage = ZM_STAGE_WAIT_DATA; }
            break;
        case ZM_ZEOF:
            s_zm.eof_count++;
            if (header->position != ZmWriterCurrentPos(&s_zm.writer)) { s_zm.tx_zrpos_count++; ZmSendHexHeader(ZM_ZRPOS, ZmWriterCurrentPos(&s_zm.writer)); }
            else
            {
                /* 首次收到 ZEOF 才做落盘收尾，后续重复 ZEOF 只重发 ZRINIT。 */
                if (s_zm.file_completed == 0U)
                {
                    ZmWriterFinalize(&s_zm.writer);
                    s_zm.file_completed = 1U;
                    ZmTraceAppend("EOF_OK ");
                }
                else
                {
                    ZmTraceAppend("EOF_DUP ");
                }
                s_zm.last_activity_tick = HAL_GetTick();
                s_zm.last_handshake_tick = s_zm.last_activity_tick;
                /* SSCOM 可能只重复发送 ZEOF 而不主动发 ZFIN，这里做兼容收尾。 */
                if (s_zm.eof_count >= ZM_SCOMM_EOF_FIN_THRESHOLD)
                {
                    s_zm.stage = ZM_STAGE_WAIT_OO;
                    s_zm.oo_count = 0U;
                    ZmTraceAppend("SCOMM_ZFIN ");
                    s_zm.tx_zfin_count++;
                    ZmSendHexHeader(ZM_ZFIN, 0U);
                }
                else
                {
                    /* ZEOF 之后仍处于协议收尾阶段，此时不能向串口插入普通提示文本。 */
                    s_zm.stage = ZM_STAGE_WAIT_HEADER;
                    ZmTraceAppend("ZRINIT ");
                    s_zm.tx_zrinit_count++;
                    ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS);
                }
            }
            break;
        case ZM_ZFIN:
            s_zm.zfin_count++;
            /* 发送端请求结束时回一个 ZFIN，并等待最终的 "OO" 结束序列。 */
            s_zm.tx_zfin_count++;
            ZmSendHexHeader(ZM_ZFIN, 0U);
            s_zm.stage = ZM_STAGE_WAIT_OO;
            s_zm.oo_count = 2U;
            s_zm.last_activity_tick = HAL_GetTick();
            break;
        case ZM_ZABORT:
        case ZM_ZCAN:
            ZmAbort("ZMODEM session aborted by sender.\r\n");
            break;
        default:
            break;
    }
}

/*
 * 功能: 处理文件信息子包，并通知发送端从当前位置继续传输。
 * 参数: subpacket - 已解析的数据子包信息。
 * 返回: 无。
 */
static void ZmHandleFileInfo(const ZmSubpacket *subpacket)
{
    (void)subpacket;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZRPOS, ZmWriterCurrentPos(&s_zm.writer));
}

/*
 * 功能: 处理 ZSINIT 子包，并回送 ZACK 进入正常接收。
 * 参数: subpacket - 已解析的数据子包信息。
 * 返回: 无。
 */
static void ZmHandleZSInit(const ZmSubpacket *subpacket)
{
    (void)subpacket;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZACK, ZmWriterCurrentPos(&s_zm.writer));
}

/*
 * 功能: 处理普通数据子包并写入目标存储。
 * 参数: subpacket - 已解析的数据子包信息。
 * 返回: 无。
 */
static void ZmHandleData(const ZmSubpacket *subpacket)
{
    /* 正文数据先写入页缓存，再根据结尾控制符决定是否立即回 ACK。 */
    ZmWriterAppend(&s_zm.writer, g_boot_proto_sub_buf, subpacket->data_len);
    if ((subpacket->frame_end == ZM_ZCRCQ) || (subpacket->frame_end == ZM_ZCRCW)) { ZmSendHexHeader(ZM_ZACK, ZmWriterCurrentPos(&s_zm.writer)); }
    if ((subpacket->frame_end == ZM_ZCRCE) || (subpacket->frame_end == ZM_ZCRCW)) { s_zm.stage = ZM_STAGE_WAIT_HEADER; }
}

/*
 * 功能: 请求发送端从当前已提交位置继续发送数据。
 * 参数: 无。
 * 返回: 无。
 */
static void ZmRequestResume(void)
{
    /* 清空当前残缺数据，并让发送端从已成功提交的位置继续发送。 */
    s_zm.rx_count = 0U;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmTraceAppend("ZRPOS ");
    s_zm.tx_zrpos_count++;
    ZmSendHexHeader(ZM_ZRPOS, ZmWriterCurrentPos(&s_zm.writer));
}

/*
 * 功能: 中止当前 ZMODEM 会话，并恢复菜单可用状态。
 * 参数: message - 提示信息或错误信息字符串。
 * 返回: 无。
 */
static void ZmAbort(const char *message)
{
    /* 中止时只恢复协议状态，不主动复位系统，便于用户回到菜单重试。 */
    ZmTraceAppend("ABORT ");
    if (message != 0) { printf("%s", message); }
    s_zm.active = 0U;
    s_zm.stage = ZM_STAGE_IDLE;
    s_zm.rx_count = 0U;
    s_zm.file_completed = 0U;
    s_zm.completion_pending = 1U;
    ZmTraceDump("ABORT");
    ZmPrintSummary("ABORT");
}

/*
 * 功能: 结束当前 ZMODEM 会话，并在写入 APP A 时触发复位。
 * 参数: 无。
 * 返回: 无。
 */
static void ZmFinish(void)
{
    uint8_t is_app;
    /* 先保存目标类型，随后统一清空会话状态。 */
    is_app = (s_zm.target == BOOT_ZMODEM_TARGET_APP_A) ? 1U : 0U;
    s_zm.active = 0U;
    s_zm.stage = ZM_STAGE_IDLE;
    s_zm.rx_count = 0U;
    s_zm.file_completed = 0U;
    s_zm.completion_pending = 1U;
    ZmTraceAppend("FINISH ");
    ZmTraceDump("DONE");
    ZmPrintSummary("DONE");
    if (is_app == 0U) { printf("ZMODEM write to W25Q64 completed.\r\n"); }
    if (is_app != 0U) { mdelay(100U); NVIC_SystemReset(); }
}

/*
 * 功能: 消费 ZFIN 后发送端附带的 OO 结束序列。
 * 参数: 无。
 * 返回: 无。
 */
static void ZmHandleOO(void)
{
    uint8_t value;
    /* ZFIN 之后发送端通常会补一个 "OO"，消费完成后再彻底结束会话。 */
    while ((s_zm.rx_count > 0U) && (s_zm.oo_count > 0U))
    {
        value = g_boot_proto_rx_buf[0];
        ZmDiscard(1U);
        if (value == 'O') { s_zm.oo_count--; ZmTraceAppend("O "); }
    }
    if (s_zm.oo_count == 0U) { ZmFinish(); }
}

/*
 * 功能: 初始化 ZMODEM 写入器上下文和页缓存。
 * 参数: writer - 协议写入器上下文。
 *       target - 目标存储区域类型。
 *       block_num - 外部 Flash 块号。
 * 返回: 无。
 */
static void ZmWriterInit(ZmWriter *writer, BootZModemTarget target, uint8_t block_num)
{
    memset(writer, 0, sizeof(*writer));
    writer->target = target;
    writer->block_num = block_num;
    ZmWriterResetPage(writer);
}

/*
 * 功能: 在首次写入前擦除目标存储区域。
 * 参数: writer - 协议写入器上下文。
 * 返回: 无。
 */
static void ZmWriterPrepare(ZmWriter *writer)
{
    if (writer->prepared != 0U) { return; }
    writer->prepared = 1U;
    /* 目标介质只在第一次写入前擦除一次，避免覆盖已落盘数据。 */
    if (writer->target == BOOT_ZMODEM_TARGET_APP_A) { ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM); }
    else { OTA_Info.Firelen[writer->block_num] = 0U; W25Q64_Erase64K(writer->block_num); }
}

/*
 * 功能: 把页缓存恢复成擦除态。
 * 参数: writer - 协议写入器上下文。
 * 返回: 无。
 */
static void ZmWriterResetPage(ZmWriter *writer)
{
    memset(BOOT_PROTO_PAGE_BUF, 0xFF, BOOT_PROTO_PAGE_BUF_SIZE);
    writer->page_len = 0U;
}

/*
 * 功能: 把页缓存中的有效数据刷写到目标存储介质。
 * 参数: writer - 协议写入器上下文。
 *       valid_len - 当前页缓存中的有效数据长度。
 * 返回: 无。
 */
static void ZmWriterFlush(ZmWriter *writer, uint16_t valid_len)
{
    uint16_t aligned_len;
    uint32_t addr;
    uint32_t page_base;
    uint16_t page_count;
    uint16_t page_index;
    if (valid_len == 0U) { return; }
    ZmWriterPrepare(writer);
    if (writer->target == BOOT_ZMODEM_TARGET_APP_A)
    {
        /* 内部 Flash 以字为单位编程，因此写入长度需要补齐到 4 字节。 */
        aligned_len = valid_len;
        if ((aligned_len & 0x03U) != 0U) { aligned_len = (uint16_t)(aligned_len + (4U - (aligned_len & 0x03U))); }
        addr = ST32F1_A_START_ADDR + writer->total_len;
        ST32F1_WriteFlash(addr, (uint32_t *)BOOT_PROTO_PAGE_BUF, aligned_len);
    }
    else
    {
        /* 外部 Flash 以 256 字节页写入，按页号顺序逐页落盘。 */
        page_count = (uint16_t)((valid_len + 255U) / 256U);
        page_base = ((uint32_t)writer->block_num * 64U * 1024U + writer->total_len) / 256U;
        for (page_index = 0U; page_index < page_count; page_index++)
        {
            W25Q64_PageWrite(&BOOT_PROTO_PAGE_BUF[(uint32_t)page_index * 256U], (uint16_t)(page_base + page_index));
        }
    }
    writer->total_len += valid_len;
    ZmWriterResetPage(writer);
}

/*
 * 功能: 把数据追加到页缓存，写满一页时自动刷写。
 * 参数: writer - 协议写入器上下文。
 *       data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void ZmWriterAppend(ZmWriter *writer, const uint8_t *data, uint16_t len)
{
    uint16_t chunk;
    /* 按页缓存逐段写入，缓存满一页就立即刷到目标介质。 */
    while (len > 0U)
    {
        chunk = (uint16_t)(ST32F1_PAGE_SIZE - writer->page_len);
        if (chunk > len) { chunk = len; }
        memcpy(&BOOT_PROTO_PAGE_BUF[writer->page_len], data, chunk);
        writer->page_len = (uint16_t)(writer->page_len + chunk);
        data += chunk;
        len = (uint16_t)(len - chunk);
        if (writer->page_len == ST32F1_PAGE_SIZE) { ZmWriterFlush(writer, ST32F1_PAGE_SIZE); }
    }
}

/*
 * 功能: 处理最后的残留页数据，并保存外部 Flash 长度信息。
 * 参数: writer - 协议写入器上下文。
 * 返回: 无。
 */
static void ZmWriterFinalize(ZmWriter *writer)
{
    /* 收尾时先补刷最后不足一页的数据，再保存镜像长度。 */
    if (writer->page_len > 0U) { ZmWriterFlush(writer, writer->page_len); }
    if (writer->target == BOOT_ZMODEM_TARGET_W25Q64)
    {
        OTA_Info.Firelen[writer->block_num] = writer->total_len;
        AT24C02_WriteOTAInfo();
    }
}
