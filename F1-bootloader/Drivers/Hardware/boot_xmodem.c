#include "boot_xmodem.h"

#include "AT24C02.h"
#include "boot_proto_buffer.h"
#include "boot_crc.h"
#include "driver_timer.h"
#include "fmc.h"
#include "main.h"
#include "w25q64.h"

#include <stdio.h>
#include <string.h>

#define BOOT_XMODEM_SOH                    0x01U
#define BOOT_XMODEM_EOT                    0x04U
#define BOOT_XMODEM_ACK                    0x06U
#define BOOT_XMODEM_NAK                    0x15U
#define BOOT_XMODEM_DATA_OFFSET            3U
#define BOOT_XMODEM_DATA_SIZE              128U
#define BOOT_XMODEM_PACKET_SIZE            133U
#define BOOT_XMODEM_CRC_OFFSET             131U
#define BOOT_XMODEM_POLL_INTERVAL_MS       1000U
#define BOOT_XMODEM_PACKETS_PER_PAGE       (ST32F1_PAGE_SIZE / BOOT_XMODEM_DATA_SIZE)
#define BOOT_XMODEM_W25Q64_PAGE_SIZE       256U
#define BOOT_XMODEM_W25Q64_PAGES_PER_WRITE (ST32F1_PAGE_SIZE / BOOT_XMODEM_W25Q64_PAGE_SIZE)
#define BOOT_XMODEM_W25Q64_BLOCK_SIZE      (64U * 1024U)

static uint16_t s_xmodem_rx_cnt;

static void BootXModem_ConsumeBytes(uint16_t count);
static void BootXModem_WriteFlashPage(void);
static void BootXModem_WriteFlashTail(void);
static void BootXModem_WriteToW25Q64(uint32_t group_index);
static void BootXModem_FinishTransfer(void);

/*
 * 功能: 重置 XMODEM 接收缓存计数器，清空当前会话状态。
 * 参数: 无。
 * 返回: 无。
 */
void BootXModem_Reset(void)
{
    s_xmodem_rx_cnt = 0U;
}

/*
 * 功能: 用户主动中止 XMODEM 传输，并恢复 Bootloader 菜单状态。
 * 参数: 无。
 * 返回: 无。
 */
void BootXModem_Abort(void)
{
    BootStaFlag &= ~(IAP_XMODEMC_FLAG | IAP_XMODEMD_FLAG | CMD5_XMODEM_FLAG | CMD_5_FLAG);
    UpdataA.XmodemNum = 0U;
    UpdataA.XmodemCRC = 0U;
    BootXModem_Reset();
    printf("XMODEM transfer aborted by user.\r\n");
}

/*
 * 功能: 按固定周期发送字符 C，请求上位机进入 XMODEM CRC 传输模式。
 * 参数: 无。
 * 返回: 无。
 * 说明: 仅在 Bootloader 处于等待 XMODEM 握手阶段时发送。
 */
void BootXModem_Poll(void)
{
    uint32_t now;

    if ((BootStaFlag & IAP_XMODEMC_FLAG) == 0U)
    {
        return;
    }

    now = HAL_GetTick();
    if ((uint32_t)(now - UpdataA.XmodemTimer) >= BOOT_XMODEM_POLL_INTERVAL_MS)
    {
        /* 周期性发送字符 C，提示上位机使用 CRC 模式发起 XMODEM 传输。 */
        printf("C");
        UpdataA.XmodemTimer = now;
    }
}

/*
 * 功能: 缓存串口接收数据，并按 XMODEM 包格式解析和处理。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 * 说明: 函数会完成包校验、ACK/NAK 应答以及向目标介质写入数据。
 */
void BootXModem_ProcessFrame(const uint8_t *data, uint16_t len)
{
    uint16_t packet_crc;

    if ((data == NULL) || (len == 0U))
    {
        return;
    }

    if ((uint32_t)s_xmodem_rx_cnt + len <= BOOT_PROTO_RX_BUF_SIZE)
    {
        /* 先把碎片化串口数据追加到协议缓存，再尝试按包解析。 */
        memcpy(&g_boot_proto_rx_buf[s_xmodem_rx_cnt], data, len);
        s_xmodem_rx_cnt = (uint16_t)(s_xmodem_rx_cnt + len);
    }
    else
    {
        BootXModem_Reset();
        printf("Buffer Overflow\r\n");
        return;
    }

    while (s_xmodem_rx_cnt != 0U)
    {
        if (g_boot_proto_rx_buf[0] == BOOT_XMODEM_SOH)
        {
            if (s_xmodem_rx_cnt < BOOT_XMODEM_PACKET_SIZE)
            {
                /* 头字节已到但整包还没收全，保留缓存等待下一帧。 */
                break;
            }

            /* 一旦收到有效数据包头，就停止继续轮询发送握手字符。 */
            BootStaFlag &= ~IAP_XMODEMC_FLAG;
            /* 分别计算本地 CRC 和包尾携带的 CRC，决定是否确认当前数据包。 */
            UpdataA.XmodemCRC = BootCrc16CcittCompute(&g_boot_proto_rx_buf[BOOT_XMODEM_DATA_OFFSET],
                                                      BOOT_XMODEM_DATA_SIZE);
            packet_crc = (uint16_t)g_boot_proto_rx_buf[BOOT_XMODEM_CRC_OFFSET] * 256U +
                         g_boot_proto_rx_buf[BOOT_XMODEM_CRC_OFFSET + 1U];

            if (UpdataA.XmodemCRC == packet_crc)
            {
                /* CRC 正确时把 128 字节载荷拷入页缓存，并累计包序号。 */
                UpdataA.XmodemNum++;
                memcpy(&UpdataA.UpDatabuff[((UpdataA.XmodemNum - 1U) % BOOT_XMODEM_PACKETS_PER_PAGE) *
                                           BOOT_XMODEM_DATA_SIZE],
                       &g_boot_proto_rx_buf[BOOT_XMODEM_DATA_OFFSET], BOOT_XMODEM_DATA_SIZE);

                if ((UpdataA.XmodemNum % BOOT_XMODEM_PACKETS_PER_PAGE) == 0U)
                {
                    /* 每累计满 1 KiB 数据就刷写一次目标介质。 */
                    BootXModem_WriteFlashPage();
                }
                printf("%c", BOOT_XMODEM_ACK);
            }
            else
            {
                printf("%c", BOOT_XMODEM_NAK);
            }

            BootXModem_ConsumeBytes(BOOT_XMODEM_PACKET_SIZE);
            continue;
        }

        if (g_boot_proto_rx_buf[0] == BOOT_XMODEM_EOT)
        {
            /* 发送端声明传输结束后，先回 ACK，再处理尾页和收尾状态。 */
            printf("%c", BOOT_XMODEM_ACK);

            if ((UpdataA.XmodemNum % BOOT_XMODEM_PACKETS_PER_PAGE) != 0U)
            {
                BootXModem_WriteFlashTail();
            }

            BootXModem_FinishTransfer();
            return;
        }

        BootXModem_ConsumeBytes(1U);
    }
}

/*
 * 功能: 丢弃已经解析完成的 XMODEM 字节，并整理剩余接收缓存。
 * 参数: count - 需要丢弃或处理的字节数。
 * 返回: 无。
 */
static void BootXModem_ConsumeBytes(uint16_t count)
{
    if (count >= s_xmodem_rx_cnt)
    {
        s_xmodem_rx_cnt = 0U;
        return;
    }

    if (s_xmodem_rx_cnt > count)
    {
        /* 把剩余未解析字节前移，继续从缓冲区起始位置解析。 */
        memmove(g_boot_proto_rx_buf, &g_boot_proto_rx_buf[count], s_xmodem_rx_cnt - count);
    }

    s_xmodem_rx_cnt = (uint16_t)(s_xmodem_rx_cnt - count);
}

/*
 * 功能: 将缓存满的一页 XMODEM 数据写入目标存储区域。
 * 参数: 无。
 * 返回: 无。
 * 说明: 函数会根据当前标志位自动选择写入内部 Flash 或外部 W25Q64。
 */
static void BootXModem_WriteFlashPage(void)
{
    uint32_t page_index;

    if ((BootStaFlag & CMD5_XMODEM_FLAG) != 0U)
    {
        /* 命令 5 场景下把整页数据刷到外部 Flash 指定块。 */
        page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE - 1U;
        BootXModem_WriteToW25Q64(page_index);
        return;
    }

    /* 默认把整页缓存直接写入 APP A 区内部 Flash。 */
    page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE - 1U;
    ST32F1_WriteFlash(ST32F1_A_START_ADDR + page_index * ST32F1_PAGE_SIZE,
                      (uint32_t *)UpdataA.UpDatabuff, ST32F1_PAGE_SIZE);
}

/*
 * 功能: 在接收到 EOT 后写入最后不足一页的 XMODEM 数据。
 * 参数: 无。
 * 返回: 无。
 */
static void BootXModem_WriteFlashTail(void)
{
    uint32_t page_index;
    uint32_t tail_len;

    if ((BootStaFlag & CMD5_XMODEM_FLAG) != 0U)
    {
        /* 外部 Flash 场景下尾页也按 1 KiB 分组写入。 */
        page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE;
        BootXModem_WriteToW25Q64(page_index);
        return;
    }

    page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE;
    /* 只把最后一页中真正接收到的数据长度写入内部 Flash。 */
    tail_len = (UpdataA.XmodemNum % BOOT_XMODEM_PACKETS_PER_PAGE) * BOOT_XMODEM_DATA_SIZE;
    ST32F1_WriteFlash(ST32F1_A_START_ADDR + page_index * ST32F1_PAGE_SIZE,
                      (uint32_t *)UpdataA.UpDatabuff, tail_len);
}

/*
 * 功能: 把当前 1 KiB 固件块拆分成多个 256 字节页写入 W25Q64。
 * 参数: group_index - 当前 1 KiB 固件块在镜像中的索引。
 * 返回: 无。
 */
static void BootXModem_WriteToW25Q64(uint32_t group_index)
{
    uint32_t page_index;
    uint32_t base_page;

    /* 把 1 KiB 数据块换算成外部 Flash 的起始页号。 */
    base_page = group_index * BOOT_XMODEM_W25Q64_PAGES_PER_WRITE +
                UpdataA.W25Q64_BlockNum * BOOT_XMODEM_W25Q64_BLOCK_SIZE / BOOT_XMODEM_W25Q64_PAGE_SIZE;

    for (page_index = 0U; page_index < BOOT_XMODEM_W25Q64_PAGES_PER_WRITE; page_index++)
    {
        W25Q64_PageWrite(&UpdataA.UpDatabuff[page_index * BOOT_XMODEM_W25Q64_PAGE_SIZE],
                         base_page + page_index);
    }
}

/*
 * 功能: 结束 XMODEM 会话，并按目标介质更新元数据或复位系统。
 * 参数: 无。
 * 返回: 无。
 * 说明: 下载到 APP A 时会触发复位，下载到 W25Q64 时会保存镜像长度。
 */
static void BootXModem_FinishTransfer(void)
{
    /* 先退出 XMODEM 接收态，再根据目标介质更新后续状态。 */
    BootStaFlag &= ~IAP_XMODEMD_FLAG;

    if ((BootStaFlag & CMD5_XMODEM_FLAG) != 0U)
    {
        BootStaFlag &= ~CMD5_XMODEM_FLAG;
        /* 外部 Flash 下载完成后，把镜像长度写回 OTA 元数据。 */
        OTA_Info.Firelen[UpdataA.W25Q64_BlockNum] = UpdataA.XmodemNum * BOOT_XMODEM_DATA_SIZE;
        AT24C02_WriteOTAInfo();
        printf("Write W25Q64 success\r\n");
        mdelay(100U);
        BootXModem_Reset();
        return;
    }

    printf("DownLoad Successfully!!!");
    mdelay(100U);
    BootXModem_Reset();
    NVIC_SystemReset();
}
