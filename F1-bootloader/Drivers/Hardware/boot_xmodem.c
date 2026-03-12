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

/* Reset the temporary XMODEM receive buffer state. */
void BootXModem_Reset(void)
{
    s_xmodem_rx_cnt = 0U;
}

/* Periodically emit the XMODEM CRC request while waiting for a sender. */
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
        printf("C");
        UpdataA.XmodemTimer = now;
    }
}

/* Buffer incoming UART bytes and consume complete XMODEM packets. */
void BootXModem_ProcessFrame(const uint8_t *data, uint16_t len)
{
    uint16_t packet_crc;

    if ((data == NULL) || (len == 0U))
    {
        return;
    }

    if ((uint32_t)s_xmodem_rx_cnt + len <= BOOT_PROTO_RX_BUF_SIZE)
    {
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
                break;
            }

            BootStaFlag &= ~IAP_XMODEMC_FLAG;
            UpdataA.XmodemCRC = BootCrc16CcittCompute(&g_boot_proto_rx_buf[BOOT_XMODEM_DATA_OFFSET],
                                                      BOOT_XMODEM_DATA_SIZE);
            packet_crc = (uint16_t)g_boot_proto_rx_buf[BOOT_XMODEM_CRC_OFFSET] * 256U +
                         g_boot_proto_rx_buf[BOOT_XMODEM_CRC_OFFSET + 1U];

            if (UpdataA.XmodemCRC == packet_crc)
            {
                UpdataA.XmodemNum++;
                memcpy(&UpdataA.UpDatabuff[((UpdataA.XmodemNum - 1U) % BOOT_XMODEM_PACKETS_PER_PAGE) *
                                           BOOT_XMODEM_DATA_SIZE],
                       &g_boot_proto_rx_buf[BOOT_XMODEM_DATA_OFFSET], BOOT_XMODEM_DATA_SIZE);

                if ((UpdataA.XmodemNum % BOOT_XMODEM_PACKETS_PER_PAGE) == 0U)
                {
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

/* Drop bytes that were already parsed from the shared protocol RX buffer. */
static void BootXModem_ConsumeBytes(uint16_t count)
{
    if (count >= s_xmodem_rx_cnt)
    {
        s_xmodem_rx_cnt = 0U;
        return;
    }

    if (s_xmodem_rx_cnt > count)
    {
        memmove(g_boot_proto_rx_buf, &g_boot_proto_rx_buf[count], s_xmodem_rx_cnt - count);
    }

    s_xmodem_rx_cnt = (uint16_t)(s_xmodem_rx_cnt - count);
}

/* Flush one fully assembled 1 KiB buffer either to APP A or to W25Q64. */
static void BootXModem_WriteFlashPage(void)
{
    uint32_t page_index;

    if ((BootStaFlag & CMD5_XMODEM_FLAG) != 0U)
    {
        page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE - 1U;
        BootXModem_WriteToW25Q64(page_index);
        return;
    }

    page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE - 1U;
    ST32F1_WriteFlash(ST32F1_A_START_ADDR + page_index * ST32F1_PAGE_SIZE,
                      (uint32_t *)UpdataA.UpDatabuff, ST32F1_PAGE_SIZE);
}

/* Flush the final partial XMODEM buffer when EOT arrives. */
static void BootXModem_WriteFlashTail(void)
{
    uint32_t page_index;
    uint32_t tail_len;

    if ((BootStaFlag & CMD5_XMODEM_FLAG) != 0U)
    {
        page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE;
        BootXModem_WriteToW25Q64(page_index);
        return;
    }

    page_index = UpdataA.XmodemNum / BOOT_XMODEM_PACKETS_PER_PAGE;
    tail_len = (UpdataA.XmodemNum % BOOT_XMODEM_PACKETS_PER_PAGE) * BOOT_XMODEM_DATA_SIZE;
    ST32F1_WriteFlash(ST32F1_A_START_ADDR + page_index * ST32F1_PAGE_SIZE,
                      (uint32_t *)UpdataA.UpDatabuff, tail_len);
}

/* Write one 1 KiB firmware chunk into four consecutive W25Q64 pages. */
static void BootXModem_WriteToW25Q64(uint32_t group_index)
{
    uint32_t page_index;
    uint32_t base_page;

    base_page = group_index * BOOT_XMODEM_W25Q64_PAGES_PER_WRITE +
                UpdataA.W25Q64_BlockNum * BOOT_XMODEM_W25Q64_BLOCK_SIZE / BOOT_XMODEM_W25Q64_PAGE_SIZE;

    for (page_index = 0U; page_index < BOOT_XMODEM_W25Q64_PAGES_PER_WRITE; page_index++)
    {
        W25Q64_PageWrite(&UpdataA.UpDatabuff[page_index * BOOT_XMODEM_W25Q64_PAGE_SIZE],
                         base_page + page_index);
    }
}

/* Finalize the XMODEM session and persist metadata when needed. */
static void BootXModem_FinishTransfer(void)
{
    BootStaFlag &= ~IAP_XMODEMD_FLAG;

    if ((BootStaFlag & CMD5_XMODEM_FLAG) != 0U)
    {
        BootStaFlag &= ~CMD5_XMODEM_FLAG;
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
