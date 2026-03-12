#include "boot_zmodem.h"

#include "AT24C02.h"
#include "boot.h"
#include "boot_crc.h"
#include "boot_proto_buffer.h"
#include "driver_timer.h"
#include "fmc.h"
#include "main.h"
#include "string.h"
#include "usart.h"
#include "w25q64.h"

#define ZM_POLL_INTERVAL_MS 1000U
#define ZM_FINISH_TIMEOUT_MS 200U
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
typedef struct { uint8_t active; uint8_t completion_pending; uint8_t file_completed; uint8_t oo_count; uint8_t subpacket_crc32; ZmStage stage; uint8_t block_num; uint16_t rx_count; uint32_t last_activity_tick; uint32_t last_handshake_tick; ZmWriter writer; BootZModemTarget target; } ZmContext;

static ZmContext s_zm;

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

/* Reset the full ZMODEM session context to its idle state. */
void BootZModem_Reset(void)
{
    memset(&s_zm, 0, sizeof(s_zm));
    s_zm.stage = ZM_STAGE_IDLE;
}

/* Arm the ZMODEM receiver and emit the initial rz/ZRINIT handshake. */
void BootZModem_Start(const BootZModemConfig *config)
{
    uint32_t now;
    if (config == 0) { return; }
    BootZModem_Reset();
    s_zm.active = 1U;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    s_zm.target = config->target;
    s_zm.block_num = config->block_num;
    now = HAL_GetTick();
    s_zm.last_activity_tick = now;
    s_zm.last_handshake_tick = now;
    ZmWriterInit(&s_zm.writer, config->target, config->block_num);
    ZmSendString("rz\r");
    ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS);
}

/* Append new UART bytes and drive the ZMODEM parser forward. */
void BootZModem_ProcessBytes(const uint8_t *data, uint16_t len)
{
    if ((s_zm.active == 0U) || (data == 0) || (len == 0U)) { return; }
    if ((uint32_t)s_zm.rx_count + (uint32_t)len > BOOT_PROTO_RX_BUF_SIZE) { ZmRequestResume(); return; }
    memcpy(&g_boot_proto_rx_buf[s_zm.rx_count], data, len);
    s_zm.rx_count = (uint16_t)(s_zm.rx_count + len);
    s_zm.last_activity_tick = HAL_GetTick();
    ZmService();
}

/* Handle handshake retransmission and finish timeouts. */
void BootZModem_Poll(void)
{
    uint32_t now;
    if (s_zm.active == 0U) { return; }
    now = HAL_GetTick();
    if ((s_zm.stage == ZM_STAGE_WAIT_HEADER) &&
        (s_zm.writer.total_len == 0U) &&
        ((uint32_t)(now - s_zm.last_handshake_tick) >= ZM_POLL_INTERVAL_MS))
    {
        s_zm.last_handshake_tick = now;
        ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS);
    }
    if ((s_zm.file_completed != 0U) &&
        (s_zm.stage == ZM_STAGE_WAIT_HEADER) &&
        ((uint32_t)(now - s_zm.last_activity_tick) >= ZM_FINISH_TIMEOUT_MS))
    {
        ZmFinish();
        return;
    }
    if ((s_zm.stage == ZM_STAGE_WAIT_OO) &&
        ((uint32_t)(now - s_zm.last_activity_tick) >= ZM_FINISH_TIMEOUT_MS)) { ZmFinish(); }
}

/* Report whether ZMODEM currently owns the UART receive stream. */
uint8_t BootZModem_IsActive(void) { return s_zm.active; }

/* Return and clear the completion flag consumed by the bootloader menu. */
uint8_t BootZModem_TakeCompletionFlag(void)
{
    uint8_t pending;
    pending = s_zm.completion_pending;
    s_zm.completion_pending = 0U;
    return pending;
}

/* Run the stage-specific ZMODEM parser until it needs more input. */
static void ZmService(void)
{
    uint8_t running;
    ZmHeader header;
    ZmSubpacket subpacket;
    ZmParseStatus status;
    running = 1U;
    while ((s_zm.active != 0U) && (running != 0U))
    {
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

/* Send one protocol byte over USART1. */
static void ZmSendByte(uint8_t data) { HAL_UART_Transmit(&huart1, &data, 1U, 0xFFFFU); }

/* Send one short protocol string over USART1. */
static void ZmSendString(const char *text) { HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)strlen(text), 0xFFFFU); }

/* Encode one byte as two lowercase hexadecimal characters. */
static void ZmSendHexByte(uint8_t value)
{
    static const char lut[] = "0123456789abcdef";
    ZmSendByte((uint8_t)lut[(value >> 4) & 0x0FU]);
    ZmSendByte((uint8_t)lut[value & 0x0FU]);
}

/* Emit a ZMODEM hex header with CRC16 protection. */
static void ZmSendHexHeader(uint8_t type, uint32_t position)
{
    uint8_t bytes[5];
    uint16_t crc;
    bytes[0] = type;
    bytes[1] = (uint8_t)(position & 0xFFU);
    bytes[2] = (uint8_t)((position >> 8) & 0xFFU);
    bytes[3] = (uint8_t)((position >> 16) & 0xFFU);
    bytes[4] = (uint8_t)((position >> 24) & 0xFFU);
    crc = BootCrc16CcittCompute(bytes, 5U);
    ZmSendByte(ZM_ZPAD); ZmSendByte(ZM_ZPAD); ZmSendByte(ZM_ZDLE); ZmSendByte(ZM_ZHEX);
    ZmSendHexByte(bytes[0]); ZmSendHexByte(bytes[1]); ZmSendHexByte(bytes[2]); ZmSendHexByte(bytes[3]); ZmSendHexByte(bytes[4]);
    ZmSendHexByte((uint8_t)((crc >> 8) & 0xFFU)); ZmSendHexByte((uint8_t)(crc & 0xFFU)); ZmSendByte('\r'); ZmSendByte('\n');
    if ((type != ZM_ZACK) && (type != ZM_ZFIN)) { ZmSendByte(0x11U); }
}

/* Decode one possibly escaped ZMODEM data byte from a byte stream. */
static ZmParseStatus ZmReadEscaped(const uint8_t *buf, uint16_t available, uint16_t *offset, uint8_t *value)
{
    uint8_t code;
    if (*offset >= available) { return ZM_PARSE_NEED_MORE; }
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

/* Parse one ZMODEM header frame when the RX buffer already contains enough data. */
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
        if (g_boot_proto_rx_buf[start] != ZM_ZPAD) { start++; continue; }
        pad = start;
        while ((pad < s_zm.rx_count) && (g_boot_proto_rx_buf[pad] == ZM_ZPAD)) { pad++; }
        if ((uint16_t)(pad + 1U) >= s_zm.rx_count) { return ZM_PARSE_NEED_MORE; }
        if (g_boot_proto_rx_buf[pad] != ZM_ZDLE) { start = pad; continue; }
        format = g_boot_proto_rx_buf[pad + 1U];
        if (format == ZM_ZHEX)
        {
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

/* Parse one ZMODEM data subpacket and validate its CRC. */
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

/* Drop bytes that were already parsed from the shared protocol RX buffer. */
static void ZmDiscard(uint16_t len)
{
    if (len >= s_zm.rx_count) { s_zm.rx_count = 0U; return; }
    memmove(g_boot_proto_rx_buf, &g_boot_proto_rx_buf[len], s_zm.rx_count - len);
    s_zm.rx_count = (uint16_t)(s_zm.rx_count - len);
}

/* React to one parsed ZMODEM header based on its frame type. */
static void ZmHandleHeader(const ZmHeader *header)
{
    switch (header->type)
    {
        case ZM_ZRQINIT: ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS); break;
        case ZM_ZSINIT: s_zm.subpacket_crc32 = header->crc32; s_zm.stage = ZM_STAGE_WAIT_ZSINIT_DATA; break;
        case ZM_ZFILE: s_zm.subpacket_crc32 = header->crc32; s_zm.stage = ZM_STAGE_WAIT_FILE_DATA; break;
        case ZM_ZDATA:
            if (header->position != s_zm.writer.total_len) { ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len); }
            else { s_zm.subpacket_crc32 = header->crc32; s_zm.stage = ZM_STAGE_WAIT_DATA; }
            break;
        case ZM_ZEOF:
            if (header->position != s_zm.writer.total_len) { ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len); }
            else
            {
                ZmWriterFinalize(&s_zm.writer);
                s_zm.file_completed = 1U;
                s_zm.last_activity_tick = HAL_GetTick();
                printf((s_zm.target == BOOT_ZMODEM_TARGET_W25Q64) ? "ZMODEM write to W25Q64 completed.\r\n" : "ZMODEM write to APP A completed.\r\n");
                s_zm.stage = ZM_STAGE_WAIT_HEADER;
                ZmSendHexHeader(ZM_ZRINIT, ZM_ZRINIT_FLAGS);
            }
            break;
        case ZM_ZFIN:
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

/* Consume the file-information subpacket and request the file payload. */
static void ZmHandleFileInfo(const ZmSubpacket *subpacket)
{
    (void)subpacket;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len);
}

/* Accept sender-init data and continue with normal file reception. */
static void ZmHandleZSInit(const ZmSubpacket *subpacket)
{
    (void)subpacket;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZACK, s_zm.writer.total_len);
}

/* Commit one ZMODEM data subpacket into the page writer. */
static void ZmHandleData(const ZmSubpacket *subpacket)
{
    ZmWriterAppend(&s_zm.writer, g_boot_proto_sub_buf, subpacket->data_len);
    if ((subpacket->frame_end == ZM_ZCRCQ) || (subpacket->frame_end == ZM_ZCRCW)) { ZmSendHexHeader(ZM_ZACK, s_zm.writer.total_len); }
    if ((subpacket->frame_end == ZM_ZCRCE) || (subpacket->frame_end == ZM_ZCRCW)) { s_zm.stage = ZM_STAGE_WAIT_HEADER; }
}

/* Ask the sender to resume from the current committed byte offset. */
static void ZmRequestResume(void)
{
    s_zm.rx_count = 0U;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len);
}

/* Abort the active ZMODEM session and leave the menu responsive again. */
static void ZmAbort(const char *message)
{
    if (message != 0) { printf("%s", message); }
    s_zm.active = 0U;
    s_zm.stage = ZM_STAGE_IDLE;
    s_zm.rx_count = 0U;
    s_zm.file_completed = 0U;
    s_zm.completion_pending = 1U;
}

/* Finish the session and reset the MCU when APP A was updated. */
static void ZmFinish(void)
{
    uint8_t is_app;
    is_app = (s_zm.target == BOOT_ZMODEM_TARGET_APP_A) ? 1U : 0U;
    s_zm.active = 0U;
    s_zm.stage = ZM_STAGE_IDLE;
    s_zm.rx_count = 0U;
    s_zm.file_completed = 0U;
    s_zm.completion_pending = 1U;
    if (is_app != 0U) { mdelay(100U); NVIC_SystemReset(); }
}

/* Consume the trailing OO sequence sent after ZFIN. */
static void ZmHandleOO(void)
{
    uint8_t value;
    while ((s_zm.rx_count > 0U) && (s_zm.oo_count > 0U))
    {
        value = g_boot_proto_rx_buf[0];
        ZmDiscard(1U);
        if (value == 'O') { s_zm.oo_count--; }
    }
    if (s_zm.oo_count == 0U) { ZmFinish(); }
}

/* Prepare the page writer used by both APP A and W25Q64 targets. */
static void ZmWriterInit(ZmWriter *writer, BootZModemTarget target, uint8_t block_num)
{
    memset(writer, 0, sizeof(*writer));
    writer->target = target;
    writer->block_num = block_num;
    ZmWriterResetPage(writer);
}

/* Erase the destination storage on the first write of the session. */
static void ZmWriterPrepare(ZmWriter *writer)
{
    if (writer->prepared != 0U) { return; }
    writer->prepared = 1U;
    if (writer->target == BOOT_ZMODEM_TARGET_APP_A) { ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM); }
    else { OTA_Info.Firelen[writer->block_num] = 0U; W25Q64_Erase64K(writer->block_num); }
}

/* Reset the scratch page buffer back to the erased pattern. */
static void ZmWriterResetPage(ZmWriter *writer)
{
    memset(BOOT_PROTO_PAGE_BUF, 0xFF, BOOT_PROTO_PAGE_BUF_SIZE);
    writer->page_len = 0U;
}

/* Flush the staged page buffer into internal flash or external SPI flash. */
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
        aligned_len = valid_len;
        if ((aligned_len & 0x03U) != 0U) { aligned_len = (uint16_t)(aligned_len + (4U - (aligned_len & 0x03U))); }
        addr = ST32F1_A_START_ADDR + writer->total_len;
        ST32F1_WriteFlash(addr, (uint32_t *)BOOT_PROTO_PAGE_BUF, aligned_len);
    }
    else
    {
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

/* Append incoming bytes into the page buffer and flush when it fills up. */
static void ZmWriterAppend(ZmWriter *writer, const uint8_t *data, uint16_t len)
{
    uint16_t chunk;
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

/* Write the final partial page and persist metadata for external flash targets. */
static void ZmWriterFinalize(ZmWriter *writer)
{
    if (writer->page_len > 0U) { ZmWriterFlush(writer, writer->page_len); }
    if (writer->target == BOOT_ZMODEM_TARGET_W25Q64)
    {
        OTA_Info.Firelen[writer->block_num] = writer->total_len;
        AT24C02_WriteOTAInfo();
    }
}
