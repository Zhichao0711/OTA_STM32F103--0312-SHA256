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
static void BootLoader_HandleAbortCommand(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleEraseBackupCommand(const BootLoaderCmdEntry *entry);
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
    { 'q', BootLoader_HandleAbortCommand },
    { 'Q', BootLoader_HandleAbortCommand },
    { 'd', BootLoader_HandleEraseBackupCommand },
    { 'D', BootLoader_HandleEraseBackupCommand },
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
/*
 * 功能: 决定启动后进入 Bootloader 命令行还是直接跳转到 APP A。
 * 参数: 无。
 * 返回: 无。
 * 说明: 函数会先检测热键，再结合 OTA 标志决定后续流程。
 */
void BootLoader_Brance(void)
{
    /* 未检测到热键时优先根据 OTA 标志决定是否自动升级或跳转 APP。 */
    if(BootLoader_Enter(30) == 0){
        if(OTA_Info.OTA_flag == OTA_SET_FLAG){
            printf("OTA update pending\r\n");
            BootStaFlag |= UPDATA_A_FLAG;
            UpdataA.W25Q64_BlockNum = 0;
        }
        else{
            /* 没有待升级镜像时直接尝试跳转到 APP A。 */
            printf("Jump to APP A\r\n");
            LOAD_A(ST32F1_A_START_ADDR);
        }
    } 
    /* 
     * 以下代码在两种情况下执行：
     * 1. 用户在2秒内输入了'w'
     * 2. 应用程序跳转失败
     */
    printf("Enter bootloader CLI\r\n");
    BootLoader_Info();
}
/*
 * 功能: 在限定时间内轮询串口接收缓冲区，检测用户是否输入进入 Bootloader 的热键。
 * 参数: timeout - 超时计数值。
 * 返回: 8 位状态值或布尔结果。
 * 说明: timeout 参数以 100 ms 为单位。
 */
static uint8_t BootLoader_Enter(uint8_t timeout)
{
    uint16_t len;
    uint16_t index;

    printf("Press 'w' within %d ms to enter bootloader CLI\r\n", timeout * 100);

    while (timeout--)
    {
        /* 在超时窗口内轮询环形缓冲区，查找是否输入了热键字符 w。 */
        while (U0CB.URxDataOUT != U0CB.URxDataIN)
        {
            len = U0CB.URxDataOUT->end - U0CB.URxDataOUT->start + 1U;
            for (index = 0U; index < len; index++)
            {
                if (U0CB.URxDataOUT->start[index] == 'w')
                {
                    /* 命中热键后消费当前帧并立即进入 Bootloader 菜单。 */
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
/*
 * 功能: 输出当前 Bootloader 支持的命令菜单。
 * 参数: 无。
 * 返回: 无。
 */
static void BootLoader_Info(void)
{
    printf("\r\n");
    printf("[1] Erase APP A\r\n");
    printf("[2] XMODEM download APP A\r\n");
    printf("[3] Set OTA version\r\n");
    printf("[4] Query OTA version\r\n");
    printf("[5] XMODEM download to W25Q64\r\n");
    printf("[6] Copy image from W25Q64 to APP A\r\n");
    printf("[7] Software reset\r\n");
    printf("[8] ZMODEM download APP A\r\n");
    printf("[9] ZMODEM download to W25Q64\r\n");
    printf("[y] YMODEM download APP A \r\n");
    printf("[Y] YMODEM download W25Q64 \r\n");
    printf("[q] Abort current transfer\r\n");
    printf("[d] Erase W25Q64 backup blocks 1~9\r\n");
    printf("[h] Show help\r\n");
}

/*
 * 功能: 重置 Bootloader 各协议模块的状态，并恢复命令状态机初始值。
 * 参数: 无。
 * 返回: 无。
 */
void BootLoader_Init(void)
{
    /* 同步清空命令状态机和三种文件传输协议的上下文。 */
    s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;
    BootXModem_Reset();
    BootYModem_Reset();
    BootZModem_Reset();
}

/*
 * 功能: 根据当前状态把一帧串口数据分发给菜单或协议处理器。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 * 说明: 函数会优先把数据交给当前激活的传输协议，避免菜单命令打断下载流程。
 */
void BootLoader_ProcessFrame(uint8_t *data, uint16_t len)
{
    uint8_t command;
    uint32_t index;

    if ((data == 0) || (len == 0U))
    {
        return;
    }

    if ((BootLoader_TryGetSingleCommand(data, len, &command) != 0U) &&
        ((command == 'q') || (command == 'Q')))
    {
        if (BootYModem_IsActive() != 0U)
        {
            BootYModem_Abort();
            BootLoader_Info();
            return;
        }

        if (BootZModem_IsActive() != 0U)
        {
            BootZModem_Abort();
            BootLoader_Info();
            return;
        }

        if ((BootStaFlag & (IAP_XMODEMC_FLAG | IAP_XMODEMD_FLAG | CMD5_XMODEM_FLAG)) != 0U)
        {
            BootXModem_Abort();
            BootLoader_Info();
            return;
        }
    }

    /* 协议下载进行中时，数据必须优先交给对应协议层，避免被菜单误解析。 */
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

    /* 正在等待块号输入时，当前帧只用于完成挂起命令。 */
    if (s_boot_cmd_state != BOOT_CMD_EXT_STATE_IDLE)
    {
        BootLoader_ProcessPendingCommandState(data, len);
        return;
    }

    /* 传统命令流程通过 BootStaFlag 进入事件模式，直到对应状态清零。 */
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

    /* 菜单空闲时把单字符命令映射到对应处理函数。 */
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

/*
 * 功能: 周期性轮询 XMODEM、YMODEM 和 ZMODEM 的后台超时逻辑。
 * 参数: 无。
 * 返回: 无。
 * 说明: 应在主循环中持续调用。
 */
void BootLoader_BackgroundTask(void)
{
    /* 三种协议都可能需要超时轮询或握手重发，因此后台统一调度。 */
    BootXModem_Poll();
    BootYModem_Poll();
    BootZModem_Poll();
    BootLoader_HandleProtocolNotifications();
}

/*
 * 功能: 把简单菜单命令转交给原有事件分发逻辑处理。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleLegacyCommandEntry(const BootLoaderCmdEntry *entry)
{
    uint8_t command_buffer[1];

    /* 旧版命令仍走 BootStaFlag 事件通道，保持原先行为兼容。 */
    command_buffer[0] = entry->command;
    BootLoader_Event(command_buffer, 1U);

    if (BootStaFlag == 0U)
    {
        BootLoader_Info();
    }
}

/*
 * 功能: 启动直接写入 APP A 的 ZMODEM 下载流程。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleZModemAppCommand(const BootLoaderCmdEntry *entry)
{
    BootZModemConfig config;

    (void)entry;

    config.target = BOOT_ZMODEM_TARGET_APP_A;
    config.block_num = 0U;

    printf("Use ZMODEM to download APP A. Please send a .bin file.\r\n");
    BootZModem_Start(&config);
}

/*
 * 功能: 提示用户输入 ZMODEM 下载使用的外部 Flash 块号。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleZModemExternalCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;

    s_boot_cmd_state = BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK;
    printf("Select W25Q64 block number for ZMODEM download (1~9).\r\n");
}

/*
 * 功能: 启动直接写入 APP A 的 YMODEM 下载流程。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleYModemAppCommand(const BootLoaderCmdEntry *entry)
{
    BootYModemConfig config;

    (void)entry;

    config.target = BOOT_YMODEM_TARGET_APP_A;
    config.block_num = 0U;

    printf("Use YMODEM to download APP A. Please send a .bin file.\r\n");
    BootYModem_Start(&config);
}

/*
 * 功能: 提示用户输入 YMODEM 下载使用的外部 Flash 块号。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleYModemExternalCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;

    s_boot_cmd_state = BOOT_CMD_EXT_STATE_WAIT_YMODEM_BLOCK;
    printf("Select W25Q64 block number for YMODEM download (1~9).\r\n");
}

/*
 * 功能: 重新显示 Bootloader 帮助菜单。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleHelpCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;
    BootLoader_Info();
}

/*
 * 功能: 手动中止当前传输协议，或在空闲时提示没有可中止的会话。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleAbortCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;

    if (BootYModem_IsActive() != 0U)
    {
        BootYModem_Abort();
    }
    else if (BootZModem_IsActive() != 0U)
    {
        BootZModem_Abort();
    }
    else if ((BootStaFlag & (IAP_XMODEMC_FLAG | IAP_XMODEMD_FLAG | CMD5_XMODEM_FLAG)) != 0U)
    {
        BootXModem_Abort();
    }
    else
    {
        printf("No active transfer to abort.\r\n");
    }

    BootLoader_Info();
}

/*
 * 功能: 擦除 W25Q64 备份区块，并清空对应的镜像长度记录。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 无。
 */
static void BootLoader_HandleEraseBackupCommand(const BootLoaderCmdEntry *entry)
{
    uint8_t block_num;

    (void)entry;

    printf("Erase W25Q64 backup blocks 1~9...\r\n");
    for (block_num = 1U; block_num <= 9U; block_num++)
    {
        OTA_Info.Firelen[block_num] = 0U;
        W25Q64_Erase64K(block_num);
    }
    AT24C02_WriteOTAInfo();
    printf("W25Q64 backup blocks erased.\r\n");
    BootLoader_Info();
}

/*
 * 功能: 从一帧串口数据中提取单个有效命令字符，并过滤空白字符。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 *       command - 命令字节或命令字符。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 当一帧中存在多个有效字符时，函数会判定为无效输入。
 */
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

/*
 * 功能: 校验块号输入是否合法，并将 ASCII 数字转换成数值块号。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 *       block_num - 外部 Flash 块号。
 * 返回: 8 位状态值或布尔结果。
 * 说明: 当前只接受字符 1 到 9。
 */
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

/*
 * 功能: 处理等待块号输入时的临时命令状态。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void BootLoader_ProcessPendingCommandState(const uint8_t *data, uint16_t len)
{
    uint8_t command;
    BootZModemConfig zmodem_config;
    BootYModemConfig ymodem_config;

    /* 当前只处理 ZMODEM/YMODEM 外部 Flash 下载命令的块号输入。 */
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
        /* 解析成功后立即启动对应协议，并把状态机切回空闲。 */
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

/*
 * 功能: 检查协议层是否已经完成传输，并在结束时重新显示菜单。
 * 参数: 无。
 * 返回: 无。
 */
static void BootLoader_HandleProtocolNotifications(void)
{
    /* 协议层结束后重新显示菜单，提示用户可继续执行下一条命令。 */
    if ((BootYModem_TakeCompletionFlag() != 0U) || (BootZModem_TakeCompletionFlag() != 0U))
    {
        BootLoader_Info();
    }
}

/*
 * 功能: 判断当前 BootStaFlag 是否匹配指定事件项。
 * 参数: entry - 命令表项或事件表项。
 * 返回: 8 位状态值或布尔结果。
 */
static uint8_t BootLoader_IsEventMatched(const BootLoaderEventEntry *entry)
{
    if (entry->mask == 0U)
    {
        return (uint8_t)(BootStaFlag == 0U);
    }

    return (uint8_t)((BootStaFlag & entry->mask) == entry->value);
}

/*
 * 功能: 处理菜单空闲状态下的单字节命令。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void BootLoader_HandleIdleMenuEvent(uint8_t *data, uint16_t len)
{
    /* 空闲菜单下的数字命令直接执行擦除、下载、版本设置和复位等动作。 */
    if ((len == 1U) && (data[0] == '1'))
    {
        printf("Erase APP A\r\n");
        ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);
    }
    else if ((len == 1U) && (data[0] == '2'))
    {
        printf("Start XMODEM download for APP A. Send a .bin file.\r\n");
        /* 下载 APP A 前先擦除目标区域，并重置 XMODEM 会话状态。 */
        ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);
        BootXModem_Reset();
        BootStaFlag |= (IAP_XMODEMC_FLAG | IAP_XMODEMD_FLAG);
        UpdataA.XmodemTimer = HAL_GetTick();
        UpdataA.XmodemNum = 0U;
    }
    else if ((len == 1U) && (data[0] == '3'))
    {
        printf("Set version, example: VER-1.0.0-2023/12/23-12:22\r\n");
        BootStaFlag |= SET_VERSION_FLAG;
    }
    else if ((len == 1U) && (data[0] == '4'))
    {
        printf("Query OTA version\r\n");
        AT24C02_ReadOTAInfo();
        printf("OTA version = %s", OTA_Info.OTA_ver);
        BootLoader_Info();
    }
    else if ((len == 1U) && (data[0] == '5'))
    {
        printf("Select W25Q64 block 1~9 for XMODEM download\r\n");
        BootStaFlag |= CMD_5_FLAG;
    }
    else if ((len == 1U) && (data[0] == '6'))
    {
        printf("Select W25Q64 block 1~9 to copy into APP A\r\n");
        BootStaFlag |= CMD_6_FLAG;
    }
    else if ((len == 1U) && (data[0] == '7'))
    {
        printf("Software reset\r\n");
        mdelay(100U);
        NVIC_SystemReset();
    }
}

/*
 * 功能: 把当前数据帧交给 XMODEM 接收器处理。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void BootLoader_HandleXModemEvent(uint8_t *data, uint16_t len)
{
    BootXModem_ProcessFrame(data, len);
}

/*
 * 功能: 解析并保存用户输入的 OTA 版本号字符串。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 * 说明: 版本号格式需要满足工程约定的 VER-x.x.x-yyyy/mm/dd-hh:mm 形式。
 */
static void BootLoader_HandleVersionEvent(uint8_t *data, uint16_t len)
{
    int temp;

    if (len == 26U)
    {
        if (sscanf((char *)data, "VER-%d.%d.%d-%d/%d/%d-%d:%d", &temp, &temp, &temp, &temp, &temp, &temp, &temp, &temp) == 8)
        {
            /* 只有格式校验通过后才覆盖 EEPROM 中保存的 OTA 版本字符串。 */
            memset(OTA_Info.OTA_ver, 0, 32U);
            memcpy(OTA_Info.OTA_ver, data, 26U);
            AT24C02_WriteOTAInfo();
            printf("Version updated\r\n");
            BootStaFlag &= ~SET_VERSION_FLAG;
            BootLoader_Info();
        }
        else
        {
            printf("Version format error\r\n");
        }
    }
    else
    {
        printf("Version length error\r\n");
    }
}

/*
 * 功能: 处理命令 5，对指定 W25Q64 块启动 XMODEM 下载。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void BootLoader_HandleCmd5Event(uint8_t *data, uint16_t len)
{
    uint8_t block_num;

    if (BootLoader_ParseBlockNumber(data, len, &block_num) != 0U)
    {
        /* 块号合法后擦除目标块，并把 XMODEM 切到写外部 Flash 模式。 */
        UpdataA.W25Q64_BlockNum = block_num;
        BootXModem_Reset();
        BootStaFlag |= (IAP_XMODEMC_FLAG | CMD5_XMODEM_FLAG | IAP_XMODEMD_FLAG);
        UpdataA.XmodemTimer = HAL_GetTick();
        UpdataA.XmodemNum = 0U;
        OTA_Info.Firelen[UpdataA.W25Q64_BlockNum] = 0U;
        W25Q64_Erase64K((uint8_t)UpdataA.W25Q64_BlockNum);
        printf("Start XMODEM download to W25Q64 block %d\r\n", UpdataA.W25Q64_BlockNum);
        BootStaFlag &= ~CMD_5_FLAG;
    }
    else
    {
        printf((len == 1U) ? "Block number error\r\n" : "Frame length error\r\n");
    }
}

/*
 * 功能: 处理命令 6，安排把指定 W25Q64 镜像复制到 APP A。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void BootLoader_HandleCmd6Event(uint8_t *data, uint16_t len)
{
    uint8_t block_num;

    if (BootLoader_ParseBlockNumber(data, len, &block_num) != 0U)
    {
        /* 这里只设置升级标志，实际拷贝动作放到主循环后台执行。 */
        UpdataA.W25Q64_BlockNum = block_num;
        BootStaFlag |= UPDATA_A_FLAG;
        BootStaFlag &= ~CMD_6_FLAG;
    }
    else
    {
        printf((len == 1U) ? "Block number error\r\n" : "Frame length error\r\n");
    }
}

/*
 * 功能: 根据当前状态标志分发对应的 Bootloader 事件处理函数。
 * 参数: data - 输入的数据或待解析的数据缓冲区。
 *       len - 数据长度，单位为字节。
 * 返回: 无。
 */
static void BootLoader_Event(uint8_t *data, uint16_t len)
{
    uint16_t index;

    /* 按事件表顺序匹配当前状态，只执行第一个命中的处理器。 */
    for (index = 0U; index < (sizeof(g_boot_event_table) / sizeof(g_boot_event_table[0])); index++)
    {
        if (BootLoader_IsEventMatched(&g_boot_event_table[index]) != 0U)
        {
            g_boot_event_table[index].handler(data, len);
            break;
        }
    }
}

/*
 * 功能: 在跳转应用前手动重载 MSP 主栈指针。
 * 参数: addr - 目标地址或寄存器地址。
 * 返回: 无。
 * 说明: 这是 ARMCC 汇编函数，用于切换到应用程序自己的栈空间。
 */
__asm void MSR_SP(uint32_t addr){
	MSR MSP, r0   					//将r0寄存器中的值写入主堆栈指针(MSP)寄存器
	BX r14      		 			//跳转到r14寄存器中保存的返回地址，实现函数返回
}

/*
 * 功能: 校验应用向量表并完成从 Bootloader 到 APP A 的跳转。
 * 参数: addr - 目标地址或寄存器地址。
 * 返回: 无。
 */
static void LOAD_A(uint32_t addr){
    BootLoaderJumpHandler app_entry;

    /* 先检查应用首地址处的栈顶是否落在 SRAM 合法范围内。 */
    if( (*(uint32_t *)addr >= 0x20000000) && (*(uint32_t *)addr <= 0x20004FFF))
    { 
        MSR_SP(*(uint32_t *)addr);          // 将应用程序的栈顶地址写入MSR寄存器
        
        /* 向量表第 2 项就是复位入口地址，作为应用入口函数调用。 */
        app_entry = (BootLoaderJumpHandler)*(uint32_t *)(addr + 4);
        
        __disable_irq();
        
        /* 跳转前清理 Bootloader 用过的外设和中断，避免污染应用环境。 */
        Bootloader_Clear();   

        app_entry();
    }
    else  printf("Jump to APP A failed\r\n");
}

/*
 * 功能: 清理 Bootloader 占用的外设和中断状态，避免影响应用启动。
 * 参数: 无。
 * 返回: 无。
 */
static void Bootloader_Clear(void)
{
    /* 把已初始化的 GPIO 退回默认态，避免和应用的引脚复用配置冲突。 */
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_All);
    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_All);
    HAL_GPIO_DeInit(GPIOC, GPIO_PIN_All);

    /* 关闭 USART1 外设级中断源，避免跳转后残留中断再次进入 Bootloader ISR。 */
    USART1->CR1 &= ~(USART_CR1_RXNEIE | USART_CR1_TXEIE | USART_CR1_PEIE);
    USART1->CR2 &= ~(USART_CR2_LBDIE);
    USART1->CR3 &= ~(USART_CR3_CTSIE | USART_CR3_EIE);

    /* 最后在 NVIC 层禁止并清除挂起位，确保应用从干净中断状态启动。 */
    NVIC_DisableIRQ(USART1_IRQn);
    NVIC_ClearPendingIRQ(USART1_IRQn);
}

