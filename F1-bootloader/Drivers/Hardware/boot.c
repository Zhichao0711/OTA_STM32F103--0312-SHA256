#include "boot.h"
#include "main.h"
#include "AT24C02.h"
#include "iic.h"
#include "spi.h"
#include "gpio.h"
#include "fmc.h"
#include "usart.h"
#include "w25q64.h"
#include "boot_zmodem.h"
#include "boot_xmodem.h"
#include "boot_ymodem.h"
#include "stm32f1xx_hal.h"
#include "driver_timer.h"

/*
任务1：设置sp：A区域，起始地址0x08007000，给到sp
任务2：设置pc，A区起始位置0x08007000+4.改为pc
任务3：跳转之前记得把B区用到的外设，寄存器复位啊！！！
*/

typedef enum
{
    BOOT_CMD_EXT_STATE_IDLE = 0U,
    BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK,
    BOOT_CMD_EXT_STATE_WAIT_YMODEM_BLOCK
} BootLoaderCmdState;

typedef void (*BootLoaderJumpHandler)(void);
typedef struct BootLoaderCmdEntry BootLoaderCmdEntry;
typedef void (*BootLoaderCmdHandler)(const BootLoaderCmdEntry *entry);
typedef void (*BootLoaderEventHandler)(uint8_t *data, uint16_t len);

typedef struct
{
    uint32_t mask;
    uint32_t value;
    BootLoaderEventHandler handler;
} BootLoaderEventEntry;

struct BootLoaderCmdEntry
{
    uint8_t command;
    BootLoaderCmdHandler handler;
};

static BootLoaderCmdState s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;

static void BootLoader_HandleLegacyCommandEntry(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleZModemAppCommand(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleZModemExternalCommand(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleYModemAppCommand(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleYModemExternalCommand(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleHelpCommand(const BootLoaderCmdEntry *entry);
static uint8_t BootLoader_Enter(uint8_t timeout);
static void BootLoader_Info(void);
static void BootLoader_Event(uint8_t *data, uint16_t len);
static uint8_t BootLoader_TryGetSingleCommand(const uint8_t *data, uint16_t len, uint8_t *command);
static uint8_t BootLoader_ParseBlockNumber(const uint8_t *data, uint16_t len, uint8_t *block_num);
static void BootLoader_ProcessPendingCommandState(const uint8_t *data, uint16_t len);
static void BootLoader_HandleProtocolNotifications(void);
static uint8_t BootLoader_IsEventMatched(const BootLoaderEventEntry *entry);
static void BootLoader_HandleIdleMenuEvent(uint8_t *data, uint16_t len);
static void BootLoader_HandleXModemEvent(uint8_t *data, uint16_t len);
static void BootLoader_HandleVersionEvent(uint8_t *data, uint16_t len);
static void BootLoader_HandleCmd5Event(uint8_t *data, uint16_t len);
static void BootLoader_HandleCmd6Event(uint8_t *data, uint16_t len);
__asm void MSR_SP(uint32_t addr);
static void LOAD_A(uint32_t addr);
static void Bootloader_Clear(void);

static const BootLoaderCmdEntry g_boot_cmd_table[] =
{
    { '1', BootLoader_HandleLegacyCommandEntry },
    { '2', BootLoader_HandleLegacyCommandEntry },
    { '3', BootLoader_HandleLegacyCommandEntry },
    { '4', BootLoader_HandleLegacyCommandEntry },
    { '5', BootLoader_HandleLegacyCommandEntry },
    { '6', BootLoader_HandleLegacyCommandEntry },
    { '7', BootLoader_HandleLegacyCommandEntry },
    { '8', BootLoader_HandleZModemAppCommand },
    { '9', BootLoader_HandleZModemExternalCommand },
    { 'y', BootLoader_HandleYModemAppCommand },
    { 'Y', BootLoader_HandleYModemExternalCommand },
    { 'h', BootLoader_HandleHelpCommand },
    { 'H', BootLoader_HandleHelpCommand },
    { '?', BootLoader_HandleHelpCommand }
};

static const BootLoaderEventEntry g_boot_event_table[] =
{
    { 0U, 0U, BootLoader_HandleIdleMenuEvent },
    { IAP_XMODEMD_FLAG, IAP_XMODEMD_FLAG, BootLoader_HandleXModemEvent },
    { SET_VERSION_FLAG, SET_VERSION_FLAG, BootLoader_HandleVersionEvent },
    { CMD_5_FLAG, CMD_5_FLAG, BootLoader_HandleCmd5Event },
    { CMD_6_FLAG, CMD_6_FLAG, BootLoader_HandleCmd6Event }
};
/**
 * @brief Bootloader核心分支控制函数
 * @note 系统启动时首先执行此函数，决定是进入应用程序还是Bootloader命令行
 * @param 无
 * @retval 无
 */
/* Decide whether to stay in the boot menu or jump directly to APP A. */
void BootLoader_Brance(void)
{
    /* 
     * BootLoader_Enter(20)：等待用户输入，参数20表示等待2秒(20×100ms)
     * 如果用户在2秒内输入小写字母'w'，函数返回1(进入Bootloader命令行)
     * 否则返回0(继续执行后续逻辑)
     */
    if(BootLoader_Enter(30) == 0){
        /* 检查OTA标志是否被设置 */
        if(OTA_Info.OTA_flag == OTA_SET_FLAG){
            /* OTA标志已设置，准备进行OTA更新 */
            printf("OTA更新\r\n");
            BootStaFlag |= UPDATA_A_FLAG;       /* 设置更新状态标志 */
            UpdataA.W25Q64_BlockNum = 0;        /* 初始化外部Flash块编号 */
        }
        else{
            /* OTA标志未设置，跳转到应用程序A区 */
            printf("OTA跳转\r\n");
            LOAD_A(ST32F1_A_START_ADDR);        /* 跳转到应用程序起始地址 */
        }
    } 
    /* 
     * 以下代码在两种情况下执行：
     * 1. 用户在2秒内输入了'w'
     * 2. 应用程序跳转失败
     */
    printf("进入Bootloader命令行\r\n");
    BootLoader_Info();     /* 显示Bootloader命令菜单 */
}
/**
 * @brief Bootloader进入检测函数
 * @note 等待用户在指定时间内输入特定字符，决定是否进入Bootloader命令行
 * @param timeout 超时时间基数，单位为100ms（总等待时间 = timeout * 100ms）
 * @retval 1 - 用户输入'w'，进入Bootloader命令行
 *         0 - 超时未输入，继续执行应用程序
 */
/* Watch the UART RX queue for the boot-menu hotkey during startup. */
static uint8_t BootLoader_Enter(uint8_t timeout)
{
    uint16_t len;
    uint16_t index;

    /* 打印提示信息，告知用户在指定时间内输入'w'进入Bootloader */
    printf("%d ms内，输入小写字母w，进入Bootloader命令行\r\n", timeout * 100);

    while (timeout--)
    {
        while (U0CB.URxDataOUT != U0CB.URxDataIN)
        {
            len = U0CB.URxDataOUT->end - U0CB.URxDataOUT->start + 1U;
            for (index = 0U; index < len; index++)
            {
                if (U0CB.URxDataOUT->start[index] == 'w')
                {
                    U0CB.URxDataOUT++;
                    if (U0CB.URxDataOUT > U0CB.URxDataEND)
                    {
                        U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
                    }
                    return 1U;
                }
            }

            U0CB.URxDataOUT++;
            if (U0CB.URxDataOUT > U0CB.URxDataEND)
            {
                U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
            }
        }

        mdelay(100);
    }

    return 0U;
}
/**
 * @brief Bootloader命令菜单显示函数
 * @note 在进入Bootloader命令行时调用，显示所有可用的操作选项
 * @param 无
 * @retval 无
 */
/* Print the currently supported bootloader command menu. */
static void BootLoader_Info(void)
{
    printf("\r\n");                            /* 输出空行，美化显示 */
    printf("[1] 擦除A区 \r\n");                 /* 显示选项1：擦除Flash A区域 */
    printf("[2] 串口IAP下载A区程序 \r\n");       /* 显示选项2：通过串口IAP方式下载程序到A区 */
    printf("[3] 设置OTA版本号 \r\n");           /* 显示选项3：设置OTA更新的版本号 */
    printf("[4] 查询OTA版本号 \r\n");           /* 显示选项4：查询当前OTA版本号 */
    printf("[5] 向外部Flash下载程序 \r\n");     /* 显示选项5：将程序下载到外部Flash(W25Q64) */
    printf("[6] 使用外部Flash内部程序 \r\n");   /* 显示选项6：使用外部Flash中存储的程序 */
    printf("[7] 软件重启 \r\n");               /* 显示选项7：执行软件重启操作 */
    printf("[8] ZMODEM下载A区程序 \r\n");
    printf("[9] ZMODEM下载到W25Q64 \r\n");
    printf("[y] YMODEM download APP A \r\n");
    printf("[Y] YMODEM download W25Q64 \r\n");
    printf("[h] 显示扩展命令 \r\n");
}

/* Reset all bootloader protocol handlers to a known idle state. */
void BootLoader_Init(void)
{
    s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;
    BootXModem_Reset();
    BootYModem_Reset();
    BootZModem_Reset();
}

/* Route one UART frame into the currently active command or protocol handler. */
void BootLoader_ProcessFrame(uint8_t *data, uint16_t len)
{
    uint8_t command;
    uint32_t index;

    if ((data == 0) || (len == 0U))
    {
        return;
    }

    if (BootYModem_IsActive() != 0U)
    {
        BootYModem_ProcessBytes(data, len);
        BootLoader_HandleProtocolNotifications();
        return;
    }

    if (BootZModem_IsActive() != 0U)
    {
        BootZModem_ProcessBytes(data, len);
        BootLoader_HandleProtocolNotifications();
        return;
    }

    if (s_boot_cmd_state != BOOT_CMD_EXT_STATE_IDLE)
    {
        BootLoader_ProcessPendingCommandState(data, len);
        return;
    }

    if (BootStaFlag != 0U)
    {
        BootLoader_Event(data, len);
        if (BootStaFlag == 0U)
        {
            BootLoader_Info();
        }
        return;
    }

    if (BootLoader_TryGetSingleCommand(data, len, &command) == 0U)
    {
        return;
    }

    for (index = 0U; index < (sizeof(g_boot_cmd_table) / sizeof(g_boot_cmd_table[0])); index++)
    {
        if (g_boot_cmd_table[index].command == command)
        {
            g_boot_cmd_table[index].handler(&g_boot_cmd_table[index]);
            return;
        }
    }

    printf("Unknown command: %c\r\n", command);
    BootLoader_Info();
}

/* Run periodic background polling for XMODEM, YMODEM, and ZMODEM. */
void BootLoader_BackgroundTask(void)
{
    BootXModem_Poll();
    BootYModem_Poll();
    BootZModem_Poll();
    BootLoader_HandleProtocolNotifications();
}

/* Forward a simple one-byte menu command into the legacy event dispatcher. */
static void BootLoader_HandleLegacyCommandEntry(const BootLoaderCmdEntry *entry)
{
    uint8_t command_buffer[1];

    command_buffer[0] = entry->command;
    BootLoader_Event(command_buffer, 1U);

    if (BootStaFlag == 0U)
    {
        BootLoader_Info();
    }
}

/* Start a ZMODEM download that writes directly to APP A. */
static void BootLoader_HandleZModemAppCommand(const BootLoaderCmdEntry *entry)
{
    BootZModemConfig config;

    (void)entry;

    config.target = BOOT_ZMODEM_TARGET_APP_A;
    config.block_num = 0U;

    printf("Use ZMODEM to download APP A. Please send a .bin file.\r\n");
    BootZModem_Start(&config);
}

/* Ask the user which external flash block should receive the ZMODEM image. */
static void BootLoader_HandleZModemExternalCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;

    s_boot_cmd_state = BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK;
    printf("Select W25Q64 block number for ZMODEM download (1~9).\r\n");
}

/* Start a YMODEM download that writes directly to APP A. */
static void BootLoader_HandleYModemAppCommand(const BootLoaderCmdEntry *entry)
{
    BootYModemConfig config;

    (void)entry;

    config.target = BOOT_YMODEM_TARGET_APP_A;
    config.block_num = 0U;

    printf("Use YMODEM to download APP A. Please send a .bin file.\r\n");
    BootYModem_Start(&config);
}

/* Ask the user which external flash block should receive the YMODEM image. */
static void BootLoader_HandleYModemExternalCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;

    s_boot_cmd_state = BOOT_CMD_EXT_STATE_WAIT_YMODEM_BLOCK;
    printf("Select W25Q64 block number for YMODEM download (1~9).\r\n");
}

/* Reprint the help menu for help aliases such as h, H, and ?. */
static void BootLoader_HandleHelpCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;
    BootLoader_Info();
}

/* Extract one non-whitespace command byte from a received frame. */
static uint8_t BootLoader_TryGetSingleCommand(const uint8_t *data, uint16_t len, uint8_t *command)
{
    uint16_t index;
    uint16_t valid_count;
    uint8_t last_valid;

    valid_count = 0U;
    last_valid = 0U;

    for (index = 0U; index < len; index++)
    {
        if ((data[index] == '\r') || (data[index] == '\n') || (data[index] == ' ') || (data[index] == '\t'))
        {
            continue;
        }

        last_valid = data[index];
        valid_count++;
        if (valid_count > 1U)
        {
            return 0U;
        }
    }

    if (valid_count == 0U)
    {
        return 0U;
    }

    *command = last_valid;
    return 1U;
}

/* Validate a block-number response and convert ASCII to a numeric block id. */
static uint8_t BootLoader_ParseBlockNumber(const uint8_t *data, uint16_t len, uint8_t *block_num)
{
    if ((len != 1U) || (data == NULL))
    {
        return 0U;
    }

    if ((data[0] < '1') || (data[0] > '9'))
    {
        return 0U;
    }

    *block_num = (uint8_t)(data[0] - '0');
    return 1U;
}

/* Finish block-selection prompts before starting external-flash transfers. */
static void BootLoader_ProcessPendingCommandState(const uint8_t *data, uint16_t len)
{
    uint8_t command;
    BootZModemConfig zmodem_config;
    BootYModemConfig ymodem_config;

    if ((s_boot_cmd_state != BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK) &&
        (s_boot_cmd_state != BOOT_CMD_EXT_STATE_WAIT_YMODEM_BLOCK))
    {
        s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;
        return;
    }

    if (BootLoader_TryGetSingleCommand(data, len, &command) == 0U)
    {
        printf("Invalid block number.\r\n");
        return;
    }

    if ((command < '1') || (command > '9'))
    {
        printf("Block number out of range.\r\n");
        return;
    }

    if (s_boot_cmd_state == BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK)
    {
        s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;
        zmodem_config.target = BOOT_ZMODEM_TARGET_W25Q64;
        zmodem_config.block_num = (uint8_t)(command - '0');
        printf("Use ZMODEM to download APP image to W25Q64 block %u.\r\n", zmodem_config.block_num);
        BootZModem_Start(&zmodem_config);
        return;
    }

    s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;
    ymodem_config.target = BOOT_YMODEM_TARGET_W25Q64;
    ymodem_config.block_num = (uint8_t)(command - '0');
    printf("Use YMODEM to download APP image to W25Q64 block %u.\r\n", ymodem_config.block_num);
    BootYModem_Start(&ymodem_config);
}

/* Show the menu again after YMODEM or ZMODEM reports a completed transfer. */
static void BootLoader_HandleProtocolNotifications(void)
{
    if ((BootYModem_TakeCompletionFlag() != 0U) || (BootZModem_TakeCompletionFlag() != 0U))
    {
        BootLoader_Info();
    }
}

/* Check whether the current boot flags match a specific event-table entry. */
static uint8_t BootLoader_IsEventMatched(const BootLoaderEventEntry *entry)
{
    if (entry->mask == 0U)
    {
        return (uint8_t)(BootStaFlag == 0U);
    }

    return (uint8_t)((BootStaFlag & entry->mask) == entry->value);
}

/* Handle one-byte commands while the bootloader is at the top-level menu. */
static void BootLoader_HandleIdleMenuEvent(uint8_t *data, uint16_t len)
{
    if ((len == 1U) && (data[0] == '1'))
    {
        printf(" 擦除A区 \r\n");
        ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);
    }
    else if ((len == 1U) && (data[0] == '2'))
    {
        printf(" 通过Xmodem协议，串口IAP下载A区程序，请用bin文件 \r\n");
        ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);
        BootXModem_Reset();
        BootStaFlag |= (IAP_XMODEMC_FLAG | IAP_XMODEMD_FLAG);
        UpdataA.XmodemTimer = HAL_GetTick();
        UpdataA.XmodemNum = 0U;
    }
    else if ((len == 1U) && (data[0] == '3'))
    {
        printf(" 设置版本号 eg:VER-1.0.0-2023/12/23-12:22 \r\n");
        BootStaFlag |= SET_VERSION_FLAG;
    }
    else if ((len == 1U) && (data[0] == '4'))
    {
        printf(" 查询版本号 \r\n");
        AT24C02_ReadOTAInfo();
        printf(" 查询版本号= %s", OTA_Info.OTA_ver);
        BootLoader_Info();
    }
    else if ((len == 1U) && (data[0] == '5'))
    {
        printf(" 下载程序到外部Flash（W25Q64）输入需要使用的块编号（1~9） \r\n");
        BootStaFlag |= CMD_5_FLAG;
    }
    else if ((len == 1U) && (data[0] == '6'))
    {
        printf(" 使用外部Flash（W25Q64）程序，实际使用的块编号（1~9） \r\n");
        BootStaFlag |= CMD_6_FLAG;
    }
    else if ((len == 1U) && (data[0] == '7'))
    {
        printf(" 重启 \r\n");
        mdelay(100U);
        NVIC_SystemReset();
    }
}

/* Pass the current frame to the active XMODEM receiver. */
static void BootLoader_HandleXModemEvent(uint8_t *data, uint16_t len)
{
    BootXModem_ProcessFrame(data, len);
}

/* Parse and persist a manually entered OTA version string. */
static void BootLoader_HandleVersionEvent(uint8_t *data, uint16_t len)
{
    int temp;

    if (len == 26U)
    {
        if (sscanf((char *)data, "VER-%d.%d.%d-%d/%d/%d-%d:%d", &temp, &temp, &temp, &temp, &temp, &temp, &temp, &temp) == 8)
        {
            memset(OTA_Info.OTA_ver, 0, 32U);
            memcpy(OTA_Info.OTA_ver, data, 26U);
            AT24C02_WriteOTAInfo();
            printf("版本号更新正确");
            BootStaFlag &= ~SET_VERSION_FLAG;
            BootLoader_Info();
        }
        else
        {
            printf("版本号格式错误");
        }
    }
    else
    {
        printf("版本号长度错误");
    }
}

/* Start an XMODEM download into the selected W25Q64 block. */
static void BootLoader_HandleCmd5Event(uint8_t *data, uint16_t len)
{
    uint8_t block_num;

    if (BootLoader_ParseBlockNumber(data, len, &block_num) != 0U)
    {
        UpdataA.W25Q64_BlockNum = block_num;
        BootXModem_Reset();
        BootStaFlag |= (IAP_XMODEMC_FLAG | CMD5_XMODEM_FLAG | IAP_XMODEMD_FLAG);
        UpdataA.XmodemTimer = HAL_GetTick();
        UpdataA.XmodemNum = 0U;
        OTA_Info.Firelen[UpdataA.W25Q64_BlockNum] = 0U;
        W25Q64_Erase64K((uint8_t)UpdataA.W25Q64_BlockNum);
        printf("通过XMODEM协议向W25Q64下载APP，bin文件，第%d个块\r\n", UpdataA.W25Q64_BlockNum);
        BootStaFlag &= ~CMD_5_FLAG;
    }
    else
    {
        printf((len == 1U) ? "编号错误" : "数据长度错误");
    }
}

/* Schedule a copy from the selected W25Q64 block into APP A flash. */
static void BootLoader_HandleCmd6Event(uint8_t *data, uint16_t len)
{
    uint8_t block_num;

    if (BootLoader_ParseBlockNumber(data, len, &block_num) != 0U)
    {
        UpdataA.W25Q64_BlockNum = block_num;
        BootStaFlag |= UPDATA_A_FLAG;
        BootStaFlag &= ~CMD_6_FLAG;
    }
    else
    {
        printf((len == 1U) ? "编号错误" : "数据长度错误");
    }
}

/**
 * @brief Bootloader事件处理函数
 * @note Bootloader的核心事件处理中心，根据用户输入和当前状态执行相应操作
 * @param data 指向接收到的数据缓冲区的指针
 * @param len 接收到的数据长度
 * @retval 无
 */
/* Dispatch state-driven bootloader events based on the current flag set. */
static void BootLoader_Event(uint8_t *data, uint16_t len)
{
    uint16_t index;

    for (index = 0U; index < (sizeof(g_boot_event_table) / sizeof(g_boot_event_table[0])); index++)
    {
        if (BootLoader_IsEventMatched(&g_boot_event_table[index]) != 0U)
        {
            g_boot_event_table[index].handler(data, len);
            break;
        }
    }
}

/**
 * @brief 设置主堆栈指针(MSP)的汇编函数
 * @note 用于在程序跳转前重新配置CPU的堆栈指针，确保新程序有正确的堆栈起始地址
 * @param addr 新的主堆栈指针(MSP)地址值，通过r0寄存器传递
 * @retval 无
 * @details 该函数执行以下操作：
 *          1. MSR MSP, r0: 将传入的地址值(存储在r0寄存器)写入主堆栈指针(MSP)寄存器
 *          2. BX r14: 从函数返回，r14寄存器保存着返回地址
 * @warning 此函数必须在程序跳转前调用，确保新程序有正确的堆栈空间
 * @example 在LOAD_A函数中使用：MSR_SP(*(uint32_t *)addr); // 设置应用程序的堆栈指针
 */
/* Load the main stack pointer before jumping into the application image. */
__asm void MSR_SP(uint32_t addr){
	MSR MSP, r0   					//将r0寄存器中的值写入主堆栈指针(MSP)寄存器
	BX r14      		 			//跳转到r14寄存器中保存的返回地址，实现函数返回
}

// C8T6ram 0x20000000-0x20004FFFF
/**
 * @brief 应用程序加载与跳转函数
 * @note Bootloader核心跳转函数，用于从Bootloader跳转到指定地址的应用程序
 * @param addr 应用程序的起始地址，通常是FLASH中的应用程序入口点
 * @retval 无
 * @details 该函数执行以下操作：
 *          1. 验证应用程序栈顶地址的有效性（必须在STM32F103C8T6的RAM范围内：0x20000000-0x20004FFFF）
 *          2. 设置应用程序的主堆栈指针(MSP)
 *          3. 获取应用程序的入口地址（位于栈顶地址+4的位置）
 *          4. 关闭全局中断，防止跳转过程中被中断干扰
 *          5. 调用Bootloader_Clear()清理Bootloader使用的外设资源
 *          6. 跳转到应用程序执行
 * @warning 1. 必须确保addr参数指向有效的应用程序起始地址
 *          2. 应用程序的栈顶地址必须在0x20000000-0x20004FFFF范围内
 *          3. 跳转前必须关闭全局中断，否则可能导致系统不稳定
 * @see MSR_SP() - 设置主堆栈指针函数
 * @see Bootloader_Clear() - Bootloader资源清理函数
 * @see BootLoaderJumpHandler - 应用程序入口函数指针类型定义
 */
/* Jump from the bootloader into an application vector table. */
static void LOAD_A(uint32_t addr){
    BootLoaderJumpHandler app_entry;

    /* 验证应用程序栈顶地址的有效性 */
    /* STM32F103C8T6的RAM地址范围是0x20000000-0x20004FFFF（20KB） */
    if( (*(uint32_t *)addr >= 0x20000000) && (*(uint32_t *)addr <= 0x20004FFFF))
    { 
        /* 设置应用程序的主堆栈指针(MSP) */
        MSR_SP(*(uint32_t *)addr);          // 将应用程序的栈顶地址写入MSR寄存器
        
        /* 获取应用程序的入口地址并转换为函数指针 */
        /* 应用程序的入口地址位于栈顶地址+4的位置（向量表的第二项） */
        app_entry = (BootLoaderJumpHandler)*(uint32_t *)(addr + 4);
        
        /* 关闭全局中断，防止跳转过程中被中断干扰 */
        __disable_irq();
        
        /* 清理Bootloader使用的外设资源，避免与应用程序冲突 */
        Bootloader_Clear();   

        /* 跳转到应用程序执行 */
        app_entry();
    }
    /* 应用程序栈顶地址无效，跳转失败 */
    else  printf("跳转A分区失败");  // 打印错误信息
}

/**
 * @brief Bootloader资源清理函数
 * @note 在从Bootloader跳转到应用程序前调用，用于清理Bootloader使用的硬件资源，避免与应用程序冲突
 * @param 无
 * @retval 无
 * @details 该函数执行以下操作：
 *          1. 去初始化所有可能使用的GPIO端口（PA、PB、PC）
 *          2. 可选地去初始化其他使用的外设（如UART1，目前被注释）
 *          3. 可选地重置系统时钟为默认状态（目前被注释）
 *          4. 可选地重置系统级寄存器（如清除SysTick挂起位，目前被注释）
 * @warning 1. 确保所有被Bootloader使用的外设都已正确去初始化
 *          2. 如果应用程序需要使用某些外设，可以选择性地不去初始化这些外设
 *          3. 跳转前必须调用此函数，否则可能导致应用程序运行不稳定
 * @see LOAD_A() - 在跳转到应用程序前调用此函数
 */
/* Deinitialize the peripherals that must not leak into the application. */
static void Bootloader_Clear(void)
{
    // 关闭 GPIO
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_All);
    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_All);
    HAL_GPIO_DeInit(GPIOC, GPIO_PIN_All);

    // 关闭 USART1 中断源
    USART1->CR1 &= ~(USART_CR1_RXNEIE | USART_CR1_TXEIE | USART_CR1_PEIE);
    USART1->CR2 &= ~(USART_CR2_LBDIE);
    USART1->CR3 &= ~(USART_CR3_CTSIE | USART_CR3_EIE);

    //  关闭 NVIC 中断
    NVIC_DisableIRQ(USART1_IRQn);
    NVIC_ClearPendingIRQ(USART1_IRQn);
}

