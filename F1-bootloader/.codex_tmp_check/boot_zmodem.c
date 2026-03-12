#include "boot_zmodem.h"

#include "AT24C02.h"
#include "boot.h"
#include "driver_timer.h"
#include "fmc.h"
#include "main.h"
#include "string.h"
#include "usart.h"
#include "w25q64.h"

#define ZM_RX_BUF_SIZE      2048U
#define ZM_SUB_PKT_SIZE     1024U
#define ZM_POLL_INTERVAL    100U
#define ZM_FINISH_TIMEOUT   20U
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

typedef enum { ZM_STAGE_IDLE = 0U, ZM_STAGE_WAIT_HEADER, ZM_STAGE_WAIT_ZSINIT_DATA, ZM_STAGE_WAIT_FILE_DATA, ZM_STAGE_WAIT_DATA, ZM_STAGE_WAIT_OO } ZmStage;
typedef enum { ZM_PARSE_OK = 0U, ZM_PARSE_NEED_MORE, ZM_PARSE_ERROR } ZmParseStatus;

typedef struct { uint8_t type; uint32_t position; uint16_t consumed; } ZmHeader;
typedef struct { uint8_t frame_end; uint16_t data_len; uint16_t consumed; } ZmSubpacket;
typedef struct { uint8_t page_buf[ST32F1_PAGE_SIZE]; uint16_t page_len; uint32_t total_len; BootZModemTarget target; uint8_t block_num; } ZmWriter;
typedef struct { uint8_t active; uint8_t completion_pending; uint8_t file_completed; uint8_t oo_count; ZmStage stage; uint8_t block_num; uint8_t rx_buf[ZM_RX_BUF_SIZE]; uint16_t rx_count; uint8_t sub_buf[ZM_SUB_PKT_SIZE]; uint32_t poll_counter; ZmWriter writer; BootZModemTarget target; } ZmContext;

static ZmContext s_zm;

static void ZmService(void);
static void ZmSendByte(uint8_t data);
static void ZmSendString(const char *text);
static void ZmSendHexByte(uint8_t value);
static void ZmSendHexHeader(uint8_t type, uint32_t position);
static uint16_t ZmCrc16Update(uint16_t crc, uint8_t data);
static uint16_t ZmCrc16Calc(const uint8_t *data, uint16_t len);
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
static void ZmWriterResetPage(ZmWriter *writer);
static void ZmWriterFlush(ZmWriter *writer, uint16_t valid_len);
static void ZmWriterAppend(ZmWriter *writer, const uint8_t *data, uint16_t len);
static void ZmWriterFinalize(ZmWriter *writer);

void BootZModem_Reset(void)
{
    memset(&s_zm, 0, sizeof(s_zm));
    s_zm.stage = ZM_STAGE_IDLE;
}

void BootZModem_Start(const BootZModemConfig *config)
{
    if (config == 0) { return; }
    BootZModem_Reset();
    s_zm.active = 1U;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    s_zm.target = config->target;
    s_zm.block_num = config->block_num;
    ZmWriterInit(&s_zm.writer, config->target, config->block_num);
    ZmSendString("rz\r");
    ZmSendHexHeader(ZM_ZRINIT, 0U);
}

void BootZModem_ProcessBytes(const uint8_t *data, uint16_t len)
{
    if ((s_zm.active == 0U) || (data == 0) || (len == 0U)) { return; }
    if ((uint32_t)s_zm.rx_count + (uint32_t)len > (uint32_t)sizeof(s_zm.rx_buf)) { ZmRequestResume(); return; }
    memcpy(&s_zm.rx_buf[s_zm.rx_count], data, len);
    s_zm.rx_count = (uint16_t)(s_zm.rx_count + len);
    s_zm.poll_counter = 0U;
    ZmService();
}

void BootZModem_Poll(void)
{
    if (s_zm.active == 0U) { return; }
    s_zm.poll_counter++;
    if ((s_zm.stage == ZM_STAGE_WAIT_HEADER) && (s_zm.writer.total_len == 0U) && (s_zm.poll_counter >= ZM_POLL_INTERVAL))
    {
        s_zm.poll_counter = 0U;
        ZmSendHexHeader(ZM_ZRINIT, 0U);
    }
    if ((s_zm.file_completed != 0U) && (s_zm.stage == ZM_STAGE_WAIT_HEADER) && (s_zm.poll_counter >= ZM_FINISH_TIMEOUT))
    {
        ZmFinish();
        return;
    }
    if ((s_zm.stage == ZM_STAGE_WAIT_OO) && (s_zm.poll_counter >= ZM_FINISH_TIMEOUT)) { ZmFinish(); }
}

uint8_t BootZModem_IsActive(void) { return s_zm.active; }

uint8_t BootZModem_TakeCompletionFlag(void)
{
    uint8_t pending;
    pending = s_zm.completion_pending;
    s_zm.completion_pending = 0U;
    return pending;
}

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

static void ZmSendByte(uint8_t data) { HAL_UART_Transmit(&huart1, &data, 1U, 0xFFFFU); }
static void ZmSendString(const char *text) { HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)strlen(text), 0xFFFFU); }

static void ZmSendHexByte(uint8_t value)
{
    static const char lut[] = "0123456789abcdef";
    ZmSendByte((uint8_t)lut[(value >> 4) & 0x0FU]);
    ZmSendByte((uint8_t)lut[value & 0x0FU]);
}

static void ZmSendHexHeader(uint8_t type, uint32_t position)
{
    uint8_t bytes[5];
    uint16_t crc;
    bytes[0] = type;
    bytes[1] = (uint8_t)(position & 0xFFU);
    bytes[2] = (uint8_t)((position >> 8) & 0xFFU);
    bytes[3] = (uint8_t)((position >> 16) & 0xFFU);
    bytes[4] = (uint8_t)((position >> 24) & 0xFFU);
    crc = ZmCrc16Calc(bytes, 5U);
    ZmSendByte(ZM_ZPAD); ZmSendByte(ZM_ZPAD); ZmSendByte(ZM_ZDLE); ZmSendByte(ZM_ZHEX);
    ZmSendHexByte(bytes[0]); ZmSendHexByte(bytes[1]); ZmSendHexByte(bytes[2]); ZmSendHexByte(bytes[3]); ZmSendHexByte(bytes[4]);
    ZmSendHexByte((uint8_t)((crc >> 8) & 0xFFU)); ZmSendHexByte((uint8_t)(crc & 0xFFU)); ZmSendByte('\r'); ZmSendByte('\n');
    if ((type != ZM_ZACK) && (type != ZM_ZFIN)) { ZmSendByte(0x11U); }
}

static uint16_t ZmCrc16Update(uint16_t crc, uint8_t data)
{
    uint8_t bit;
    crc ^= (uint16_t)((uint16_t)data << 8);
    for (bit = 0U; bit < 8U; bit++) { crc = ((crc & 0x8000U) != 0U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1); }
    return crc;
}

static uint16_t ZmCrc16Calc(const uint8_t *data, uint16_t len)
{
    uint16_t crc;
    uint16_t i;
    crc = 0U;
    for (i = 0U; i < len; i++) { crc = ZmCrc16Update(crc, data[i]); }
    return crc;
}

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
    ZmParseStatus status;
    start = 0U;
    while (start < s_zm.rx_count)
    {
        if (s_zm.rx_buf[start] != ZM_ZPAD) { start++; continue; }
        pad = start;
        while ((pad < s_zm.rx_count) && (s_zm.rx_buf[pad] == ZM_ZPAD)) { pad++; }
        if ((uint16_t)(pad + 1U) >= s_zm.rx_count) { return ZM_PARSE_NEED_MORE; }
        if (s_zm.rx_buf[pad] != ZM_ZDLE) { start = pad; continue; }
        format = s_zm.rx_buf[pad + 1U];
        if (format == ZM_ZHEX)
        {
            index = (uint16_t)(pad + 2U);
            if ((uint16_t)(s_zm.rx_count - index) < 14U) { return ZM_PARSE_NEED_MORE; }
            for (i = 0U; i < 7U; i++)
            {
                high = s_zm.rx_buf[index];
                low = s_zm.rx_buf[index + 1U];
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
            crc_calc = ZmCrc16Calc(raw, 5U);
            if (crc_rx != crc_calc) { ZmDiscard((uint16_t)(start + 1U)); start = 0U; continue; }
            header->type = raw[0];
            header->position = (uint32_t)raw[1] | ((uint32_t)raw[2] << 8) | ((uint32_t)raw[3] << 16) | ((uint32_t)raw[4] << 24);
            consumed = index;
            while ((consumed < s_zm.rx_count) && ((s_zm.rx_buf[consumed] == '\r') || (s_zm.rx_buf[consumed] == '\n') || (s_zm.rx_buf[consumed] == 0x11U) || (s_zm.rx_buf[consumed] == 0x13U))) { consumed++; }
            header->consumed = consumed;
            ZmDiscard(consumed);
            return ZM_PARSE_OK;
        }
        if (format == ZM_ZBIN)
        {
            index = (uint16_t)(pad + 2U);
            for (i = 0U; i < 7U; i++)
            {
                status = ZmReadEscaped(s_zm.rx_buf, s_zm.rx_count, &index, &raw[i]);
                if (status != ZM_PARSE_OK) { return status; }
            }
            crc_rx = (uint16_t)(((uint16_t)raw[5] << 8) | raw[6]);
            crc_calc = ZmCrc16Calc(raw, 5U);
            if (crc_rx != crc_calc) { ZmDiscard((uint16_t)(start + 1U)); start = 0U; continue; }
            header->type = raw[0];
            header->position = (uint32_t)raw[1] | ((uint32_t)raw[2] << 8) | ((uint32_t)raw[3] << 16) | ((uint32_t)raw[4] << 24);
            header->consumed = index;
            ZmDiscard(header->consumed);
            return ZM_PARSE_OK;
        }
        if (format == ZM_ZBIN32) { ZmDiscard((uint16_t)(start + 1U)); ZmSendHexHeader(ZM_ZNAK, s_zm.writer.total_len); return ZM_PARSE_NEED_MORE; }
        start = (uint16_t)(pad + 1U);
    }
    if (s_zm.rx_count > 4U) { ZmDiscard((uint16_t)(s_zm.rx_count - 4U)); }
    return ZM_PARSE_NEED_MORE;
}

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
    ZmParseStatus status;
    offset = 0U; len = 0U; crc_calc = 0U;
    while (offset < s_zm.rx_count)
    {
        byte = s_zm.rx_buf[offset];
        if (byte != ZM_ZDLE)
        {
            if (len >= ZM_SUB_PKT_SIZE) { return ZM_PARSE_ERROR; }
            s_zm.sub_buf[len++] = byte;
            crc_calc = ZmCrc16Update(crc_calc, byte);
            offset++;
            continue;
        }
        if ((uint16_t)(offset + 1U) >= s_zm.rx_count) { return ZM_PARSE_NEED_MORE; }
        frame_end = s_zm.rx_buf[offset + 1U];
        if ((frame_end == ZM_ZCRCE) || (frame_end == ZM_ZCRCG) || (frame_end == ZM_ZCRCQ) || (frame_end == ZM_ZCRCW))
        {
            offset = (uint16_t)(offset + 2U);
            crc_calc = ZmCrc16Update(crc_calc, frame_end);
            status = ZmReadEscaped(s_zm.rx_buf, s_zm.rx_count, &offset, &crc_hi);
            if (status != ZM_PARSE_OK) { return status; }
            status = ZmReadEscaped(s_zm.rx_buf, s_zm.rx_count, &offset, &crc_lo);
            if (status != ZM_PARSE_OK) { return status; }
            crc_rx = (uint16_t)(((uint16_t)crc_hi << 8) | crc_lo);
            if (crc_rx != crc_calc) { return ZM_PARSE_ERROR; }
            subpacket->frame_end = frame_end;
            subpacket->data_len = len;
            subpacket->consumed = offset;
            ZmDiscard(offset);
            return ZM_PARSE_OK;
        }
        status = ZmReadEscaped(s_zm.rx_buf, s_zm.rx_count, &offset, &byte);
        if (status != ZM_PARSE_OK) { return status; }
        if (len >= ZM_SUB_PKT_SIZE) { return ZM_PARSE_ERROR; }
        s_zm.sub_buf[len++] = byte;
        crc_calc = ZmCrc16Update(crc_calc, byte);
    }
    return ZM_PARSE_NEED_MORE;
}

static void ZmDiscard(uint16_t len)
{
    if (len >= s_zm.rx_count) { s_zm.rx_count = 0U; return; }
    memmove(s_zm.rx_buf, &s_zm.rx_buf[len], s_zm.rx_count - len);
    s_zm.rx_count = (uint16_t)(s_zm.rx_count - len);
}

static void ZmHandleHeader(const ZmHeader *header)
{
    switch (header->type)
    {
        case ZM_ZRQINIT: ZmSendHexHeader(ZM_ZRINIT, 0U); break;
        case ZM_ZSINIT: s_zm.stage = ZM_STAGE_WAIT_ZSINIT_DATA; break;
        case ZM_ZFILE: s_zm.stage = ZM_STAGE_WAIT_FILE_DATA; break;
        case ZM_ZDATA:
            if (header->position != s_zm.writer.total_len) { ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len); }
            else { s_zm.stage = ZM_STAGE_WAIT_DATA; }
            break;
        case ZM_ZEOF:
            if (header->position != s_zm.writer.total_len) { ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len); }
            else
            {
                ZmWriterFinalize(&s_zm.writer);
                s_zm.file_completed = 1U;
                s_zm.poll_counter = 0U;
                printf((s_zm.target == BOOT_ZMODEM_TARGET_W25Q64) ? "ZMODEM write to W25Q64 completed.\r\n" : "ZMODEM write to APP A completed.\r\n");
                s_zm.stage = ZM_STAGE_WAIT_HEADER;
                ZmSendHexHeader(ZM_ZRINIT, 0U);
            }
            break;
        case ZM_ZFIN:
            ZmSendHexHeader(ZM_ZFIN, 0U);
            s_zm.stage = ZM_STAGE_WAIT_OO;
            s_zm.oo_count = 2U;
            s_zm.poll_counter = 0U;
            break;
        case ZM_ZABORT:
        case ZM_ZCAN:
            ZmAbort("ZMODEM session aborted by sender.\r\n");
            break;
        default:
            break;
    }
}

static void ZmHandleFileInfo(const ZmSubpacket *subpacket)
{
    (void)subpacket;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len);
}

static void ZmHandleZSInit(const ZmSubpacket *subpacket)
{
    (void)subpacket;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZACK, s_zm.writer.total_len);
}

static void ZmHandleData(const ZmSubpacket *subpacket)
{
    ZmWriterAppend(&s_zm.writer, s_zm.sub_buf, subpacket->data_len);
    if ((subpacket->frame_end == ZM_ZCRCQ) || (subpacket->frame_end == ZM_ZCRCW)) { ZmSendHexHeader(ZM_ZACK, s_zm.writer.total_len); }
    if ((subpacket->frame_end == ZM_ZCRCE) || (subpacket->frame_end == ZM_ZCRCW)) { s_zm.stage = ZM_STAGE_WAIT_HEADER; }
}

static void ZmRequestResume(void)
{
    s_zm.rx_count = 0U;
    s_zm.stage = ZM_STAGE_WAIT_HEADER;
    ZmSendHexHeader(ZM_ZRPOS, s_zm.writer.total_len);
}

static void ZmAbort(const char *message)
{
    if (message != 0) { printf("%s", message); }
    s_zm.active = 0U;
    s_zm.stage = ZM_STAGE_IDLE;
    s_zm.rx_count = 0U;
    s_zm.file_completed = 0U;
    s_zm.completion_pending = 1U;
}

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

static void ZmHandleOO(void)
{
    uint8_t value;
    while ((s_zm.rx_count > 0U) && (s_zm.oo_count > 0U))
    {
        value = s_zm.rx_buf[0];
        ZmDiscard(1U);
        if (value == 'O') { s_zm.oo_count--; }
    }
    if (s_zm.oo_count == 0U) { ZmFinish(); }
}

static void ZmWriterInit(ZmWriter *writer, BootZModemTarget target, uint8_t block_num)
{
    memset(writer, 0, sizeof(*writer));
    writer->target = target;
    writer->block_num = block_num;
    ZmWriterResetPage(writer);
    if (target == BOOT_ZMODEM_TARGET_APP_A) { ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM); }
    else { OTA_Info.Firelen[block_num] = 0U; W25Q64_Erase64K(block_num); }
}

static void ZmWriterResetPage(ZmWriter *writer)
{
    memset(writer->page_buf, 0xFF, sizeof(writer->page_buf));
    writer->page_len = 0U;
}

static void ZmWriterFlush(ZmWriter *writer, uint16_t valid_len)
{
    uint16_t aligned_len;
    uint32_t addr;
    uint32_t page_base;
    uint16_t page_count;
    uint16_t page_index;
    if (valid_len == 0U) { return; }
    if (writer->target == BOOT_ZMODEM_TARGET_APP_A)
    {
        aligned_len = valid_len;
        if ((aligned_len & 0x03U) != 0U) { aligned_len = (uint16_t)(aligned_len + (4U - (aligned_len & 0x03U))); }
        addr = ST32F1_A_START_ADDR + writer->total_len;
        ST32F1_WriteFlash(addr, (uint32_t *)writer->page_buf, aligned_len);
    }
    else
    {
        page_count = (uint16_t)((valid_len + 255U) / 256U);
        page_base = ((uint32_t)writer->block_num * 64U * 1024U + writer->total_len) / 256U;
        for (page_index = 0U; page_index < page_count; page_index++)
        {
            W25Q64_PageWrite(&writer->page_buf[(uint32_t)page_index * 256U], (uint16_t)(page_base + page_index));
        }
    }
    writer->total_len += valid_len;
    ZmWriterResetPage(writer);
}

static void ZmWriterAppend(ZmWriter *writer, const uint8_t *data, uint16_t len)
{
    uint16_t chunk;
    while (len > 0U)
    {
        chunk = (uint16_t)(ST32F1_PAGE_SIZE - writer->page_len);
        if (chunk > len) { chunk = len; }
        memcpy(&writer->page_buf[writer->page_len], data, chunk);
        writer->page_len = (uint16_t)(writer->page_len + chunk);
        data += chunk;
        len = (uint16_t)(len - chunk);
        if (writer->page_len == ST32F1_PAGE_SIZE) { ZmWriterFlush(writer, ST32F1_PAGE_SIZE); }
    }
}

static void ZmWriterFinalize(ZmWriter *writer)
{
    if (writer->page_len > 0U) { ZmWriterFlush(writer, writer->page_len); }
    if (writer->target == BOOT_ZMODEM_TARGET_W25Q64)
    {
        OTA_Info.Firelen[writer->block_num] = writer->total_len;
        AT24C02_WriteOTAInfo();
    }
}
