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
#include "stm32f1xx_hal.h"
#include "driver_timer.h"

/*
任务1：设置sp：A区域，起始地址0x08007000，给到sp
任务2：设置pc，A区起始位置0x08007000+4.改为pc
任务3：跳转之前记得把B区用到的外设，寄存器复位啊！！！
*/

static uint8_t XModem_RxBuf[1024];  // 缓冲区，防止溢出
static uint16_t XModem_RxCnt = 0;   // 缓冲区内的数据长度

typedef enum
{
    BOOT_CMD_EXT_STATE_IDLE = 0U,
    BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK
} BootLoaderCmdState;

typedef struct BootLoaderCmdEntry BootLoaderCmdEntry;
typedef void (*BootLoaderCmdHandler)(const BootLoaderCmdEntry *entry);

struct BootLoaderCmdEntry
{
    uint8_t command;
    BootLoaderCmdHandler handler;
};

static BootLoaderCmdState s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;

static void BootLoader_HandleLegacyCommandEntry(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleZModemAppCommand(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleZModemExternalCommand(const BootLoaderCmdEntry *entry);
static void BootLoader_HandleHelpCommand(const BootLoaderCmdEntry *entry);
static uint8_t BootLoader_TryGetSingleCommand(const uint8_t *data, uint16_t len, uint8_t *command);
static void BootLoader_ProcessPendingCommandState(const uint8_t *data, uint16_t len);
static void BootLoader_HandleProtocolNotifications(void);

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
    { 'h', BootLoader_HandleHelpCommand },
    { 'H', BootLoader_HandleHelpCommand },
    { '?', BootLoader_HandleHelpCommand }
};

load_a load_A;
/**
 * @brief Bootloader核心分支控制函数
 * @note 系统启动时首先执行此函数，决定是进入应用程序还是Bootloader命令行
 * @param 无
 * @retval 无
 */
void BootLoader_Brance(void)
{
    /* 
     * BootLoader_Enter(20)：等待用户输入，参数20表示等待2秒(20×100ms)
     * 如果用户在2秒内输入小写字母'w'，函数返回1(进入Bootloader命令行)
     * 否则返回0(继续执行后续逻辑)
     */
    if(BootLoader_Enter(20) == 0){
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
uint8_t BootLoader_Enter(uint8_t timeout)
{
    /* 打印提示信息，告知用户在指定时间内输入'w'进入Bootloader */
    printf("%d ms内，输入小写字母w，进入Bootloader命令行\r\n", timeout * 100);   
    /* 循环等待用户输入，每次循环延迟100ms */
    while(timeout--){
        mdelay(100);  /* 延迟100ms */       
        /* 检查串口接收缓冲区第一个字符是否为'w' */
        if(U0_RxBuff[0] == 'w'){
            return 1;  /* 输入正确，返回1表示进入Bootloader */
        }
    }  
    return 0;  /* 超时未输入，返回0表示继续执行应用程序 */
}
/**
 * @brief Bootloader命令菜单显示函数
 * @note 在进入Bootloader命令行时调用，显示所有可用的操作选项
 * @param 无
 * @retval 无
 */
void BootLoader_Info(void)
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
    printf("[h] 显示扩展命令 \r\n");
}

void BootLoader_Init(void)
{
    s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;
    BootZModem_Reset();
}

void BootLoader_ProcessFrame(uint8_t *data, uint16_t len)
{
    uint8_t command;
    uint32_t index;

    if ((data == 0) || (len == 0U))
    {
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

void BootLoader_BackgroundTask(void)
{
    if ((BootStaFlag & IAP_XMODEMC_FLAG) != 0U)
    {
        if (UpdataA.XmodemTimer >= 100U)
        {
            printf("C");
            UpdataA.XmodemTimer = 0U;
        }
        UpdataA.XmodemTimer++;
    }

    BootZModem_Poll();
    BootLoader_HandleProtocolNotifications();
}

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

static void BootLoader_HandleZModemAppCommand(const BootLoaderCmdEntry *entry)
{
    BootZModemConfig config;

    (void)entry;

    config.target = BOOT_ZMODEM_TARGET_APP_A;
    config.block_num = 0U;

    printf("Use ZMODEM to download APP A. Please send a .bin file.\r\n");
    BootZModem_Start(&config);
}

static void BootLoader_HandleZModemExternalCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;

    s_boot_cmd_state = BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK;
    printf("Select W25Q64 block number for ZMODEM download (1~9).\r\n");
}

static void BootLoader_HandleHelpCommand(const BootLoaderCmdEntry *entry)
{
    (void)entry;
    BootLoader_Info();
}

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

static void BootLoader_ProcessPendingCommandState(const uint8_t *data, uint16_t len)
{
    uint8_t command;
    BootZModemConfig config;

    if (s_boot_cmd_state != BOOT_CMD_EXT_STATE_WAIT_ZMODEM_BLOCK)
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

    s_boot_cmd_state = BOOT_CMD_EXT_STATE_IDLE;

    config.target = BOOT_ZMODEM_TARGET_W25Q64;
    config.block_num = (uint8_t)(command - '0');

    printf("Use ZMODEM to download APP image to W25Q64 block %u.\r\n", config.block_num);
    BootZModem_Start(&config);
}

static void BootLoader_HandleProtocolNotifications(void)
{
    if (BootZModem_TakeCompletionFlag() != 0U)
    {
        BootLoader_Info();
    }
}

/**
 * @brief Bootloader事件处理函数
 * @note Bootloader的核心事件处理中心，根据用户输入和当前状态执行相应操作
 * @param data 指向接收到的数据缓冲区的指针
 * @param len 接收到的数据长度
 * @retval 无
 */
void BootLoader_Event(uint8_t *data, uint16_t len)
{
    int temp, i;  // 临时变量，用于版本号解析和循环计数
    /* 情况1：BootStaFlag为0，表示当前处于空闲状态，处理主菜单命令 */
    if(BootStaFlag == 0){
        /* 处理命令[1]：擦除A区 */
        if(len == 1 && data[0] == '1'){
            printf(" 擦除A区 \r\n");    
            ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);  // 擦除应用程序A区
        }
        /* 处理命令[2]：串口IAP下载A区程序 */
        else if(len == 1 && data[0] == '2'){
            printf(" 通过Xmodem协议，串口IAP下载A区程序，请用bin文件 \r\n");
            ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);  // 擦除应用程序A区
            BootStaFlag |= (IAP_XMODEMC_FLAG | IAP_XMODEMD_FLAG);  		// 设置Xmodem传输标志
            UpdataA.XmodemTimer = 0;  									// 重置Xmodem定时器
            UpdataA.XmodemNum = 0;   							 		// 重置Xmodem包计数器
        }
        /* 处理命令[3]：设置OTA版本号 */
        else if(len == 1 && data[0] == '3'){
            printf(" 设置版本号 eg:VER-1.0.0-2023/12/23-12:22 \r\n");
            BootStaFlag |= SET_VERSION_FLAG;  // 设置版本号设置标志
        }
        /* 处理命令[4]：查询OTA版本号 */
        else if(len == 1 && data[0] == '4'){
            printf(" 查询版本号 \r\n");
            AT24C02_ReadOTAInfo();  // 从AT24C02读取OTA信息
            printf(" 查询版本号= %s", OTA_Info.OTA_ver);  // 打印版本号
            BootLoader_Info();  // 重新显示命令菜单
        }
        /* 处理命令[5]：向外部Flash下载程序 */
        else if(len == 1 && data[0] == '5'){
            printf(" 下载程序到外部Flash（W25Q64）输入需要使用的块编号（1~9） \r\n");
            BootStaFlag |= CMD_5_FLAG;  // 设置命令5标志
        }
        /* 处理命令[6]：使用外部Flash内部程序 */
        else if(len == 1 && data[0] == '6'){
            printf(" 使用外部Flash（W25Q64）程序，实际使用的块编号（1~9） \r\n");
            BootStaFlag |= CMD_6_FLAG;  // 设置命令6标志
        }
        /* 处理命令[7]：软件重启 */
        else if(len == 1 && data[0] == '7'){
            printf(" 重启 \r\n");
            mdelay(100);  // 短暂延迟，确保消息发送完成
            NVIC_SystemReset();  // 执行软件复位
        }
    }
    /* 情况2：正在进行Xmodem数据传输 */
    else if(BootStaFlag & IAP_XMODEMD_FLAG)
    {
        /*--------------------- 1. 接收缓存保护 ---------------------*/
        /* 将串口新数据拼接到静态缓冲区，防止溢出 */
        if(XModem_RxCnt + len <= sizeof(XModem_RxBuf))
        {
            memcpy(&XModem_RxBuf[XModem_RxCnt], data, len);
            XModem_RxCnt += len;
        }
        else
        {
            XModem_RxCnt = 0;                 /* 溢出后丢弃已收数据 */
            printf("Buffer Overflow\r\n");
        }

        /*--------------------- 2. 数据包解析循环 ---------------------*/
        /* 只要缓冲区里还有数据就继续处理，直到拆完所有完整包 */
        while(1)
        {
            if(XModem_RxCnt == 0) break;      /* 缓冲区空，退出循环 */

            /*========== 2.1 普通数据包（ID=0x01，133字节）==========*/
            if(XModem_RxBuf[0] == 0x01)
            {
                /* 不足一个完整包则等待后续数据 */
                if(XModem_RxCnt < 133) break;

                /* 清除“等待首包”标志，正式进入流控状态 */
                BootStaFlag &= ~IAP_XMODEMC_FLAG;

                /* 计算128字节有效负载的CRC16 */
                UpdataA.XmodemCRC = Xmodem_CRC16(&XModem_RxBuf[3], 128);
                uint16_t packet_crc = (uint16_t)XModem_RxBuf[131] * 256 + XModem_RxBuf[132];

                /* CRC 正确 → 存数据 + 回 ACK(0x06) */
                if(UpdataA.XmodemCRC == packet_crc)
                {
                    UpdataA.XmodemNum++;        /* 全局包序号递增 */

                    /* 将128字节负载拷贝到临时页缓冲区 */
                    memcpy(&UpdataA.UpDatabuff[((UpdataA.XmodemNum - 1) % (ST32F1_PAGE_SIZE / 128)) * 128],
                           &XModem_RxBuf[3], 128);

                    /* 若页缓冲区满1KB，则执行一次Flash写（或W25Q64写） */
                    if((UpdataA.XmodemNum % (ST32F1_PAGE_SIZE / 128)) == 0)
                    {
                        if(BootStaFlag & CMD5_XMODEM_FLAG)          /* 下载到外部Flash */
                        {
                            for(i = 0; i < 4; i++)
                            {
                                W25Q64_PageWrite(&UpdataA.UpDatabuff[i * 256],
                                                 (UpdataA.XmodemNum / 8 - 1) * 4 + i +
                                                 UpdataA.W25Q64_BlockNum * 64 * 1024 / 256);
                            }
                        }
                        else                                        /* 下载到内部Flash A区 */
                        {
                            ST32F1_WriteFlash(ST32F1_A_START_ADDR +
                                              ((UpdataA.XmodemNum / (ST32F1_PAGE_SIZE / 128)) - 1) * ST32F1_PAGE_SIZE,
                                              (uint32_t *)UpdataA.UpDatabuff, ST32F1_PAGE_SIZE);
                        }
                    }
                    printf("\x06");     /* 回 ACK */
                }
                else
                {
                    printf("\x15");     /* CRC 错误 → 回 NAK */
                }

                /* 从缓冲区移除已处理包（133字节） */
                if(XModem_RxCnt > 133)
                {
                    memmove(XModem_RxBuf, &XModem_RxBuf[133], XModem_RxCnt - 133);
                }
                XModem_RxCnt -= 133;
                continue;               /* 继续检查是否还有完整包 */
            }

            /*========== 2.2 结束包（ID=0x04，EOT）==========*/
            else if(XModem_RxBuf[0] == 0x04)
            {
                printf("\x06");         /* 回 ACK */

                /* 若最后一页不足1KB，把剩余数据补写 */
                if((UpdataA.XmodemNum % (ST32F1_PAGE_SIZE / 128)) != 0)
                {
                    if(BootStaFlag & CMD5_XMODEM_FLAG)          /* 外部Flash */
                    {
                        for(i = 0; i < 4; i++)
                        {
                            W25Q64_PageWrite(&UpdataA.UpDatabuff[i * 256],
                                             (UpdataA.XmodemNum / 8) * 4 + i +
                                             UpdataA.W25Q64_BlockNum * 64 * 1024 / 256);
                        }
                    }
                    else                                        /* 内部Flash A区 */
                    {
                        ST32F1_WriteFlash(ST32F1_A_START_ADDR +
                                          (UpdataA.XmodemNum / (ST32F1_PAGE_SIZE / 128)) * ST32F1_PAGE_SIZE,
                                          (uint32_t *)UpdataA.UpDatabuff,
                                          (UpdataA.XmodemNum % (ST32F1_PAGE_SIZE / 128)) * 128);
                    }
                }

                /* 退出XMODEM接收状态 */
                BootStaFlag &= ~IAP_XMODEMD_FLAG;

                /*========== 2.2.1 下载到外部Flash（W25Q64）==========*/
                if(BootStaFlag & CMD5_XMODEM_FLAG)
                {
                    BootStaFlag &= ~CMD5_XMODEM_FLAG;
                    OTA_Info.Firelen[UpdataA.W25Q64_BlockNum] = UpdataA.XmodemNum * 128;
                    AT24C02_WriteOTAInfo();
                    printf("写入外部Flash——W25Q64成功");
                    mdelay(100);
                    BootLoader_Info();      /* 回到命令菜单 */
                }
                /*========== 2.2.2 下载到内部Flash A区 ==========*/
                else
                {
                    printf("DownLoad Successfully！！！");
                    mdelay(100);
                    NVIC_SystemReset();     /* 软件复位，稍后跳转到A区APP */
                }

                XModem_RxCnt = 0;
                return;                 /* 处理完毕，直接返回 */
            }

            /*========== 2.3 非法字节，滑动窗口 ==========*/
            else
            {
                /* 丢弃首字节，继续检查 */
                if(XModem_RxCnt > 0)
                {
                    memmove(XModem_RxBuf, &XModem_RxBuf[1], XModem_RxCnt - 1);
                    XModem_RxCnt--;
                }
            }
        }
    }

    /* 情况3：正在设置OTA版本号 */
    else if(BootStaFlag & SET_VERSION_FLAG){
        /* 版本号长度必须为26个字符 */
        if(len == 26){
            /* 检查版本号格式是否正确 */
            if(sscanf((char *)data, "VER-%d.%d.%d-%d/%d/%d-%d:%d", &temp, &temp, &temp, &temp, &temp, &temp, &temp, &temp) == 8){
                memset(OTA_Info.OTA_ver, 0, 32);  // 清空版本号缓冲区
                memcpy(OTA_Info.OTA_ver, data, 26);  // 复制新的版本号
                AT24C02_WriteOTAInfo();  // 保存到AT24C02
                printf("版本号更新正确");
                BootStaFlag &= ~SET_VERSION_FLAG;  // 清除版本号设置标志
                BootLoader_Info();  // 重新显示命令菜单
            }else{
                printf("版本号格式错误");
            }
        }else{
            printf("版本号长度错误");
        }
    }
    /* 情况4：正在处理命令[5]，等待用户输入外部Flash块编号 */
    else if(BootStaFlag & CMD_5_FLAG){
        if(len == 1){
            /* 检查输入的块编号是否在1~9范围内 */
            if((data[0] >= 0x31) && (data[0] <= 0x39)){
                UpdataA.W25Q64_BlockNum = data[0] - 0x30;  													// 转换为数值型块编号
                /* 设置Xmodem传输标志和外部Flash传输标志 */
                BootStaFlag |= (IAP_XMODEMC_FLAG | CMD5_XMODEM_FLAG | IAP_XMODEMD_FLAG);
                UpdataA.XmodemTimer = 0; 																	// 重置Xmodem定时器
                UpdataA.XmodemNum = 0;   																	// 重置Xmodem包计数器
                OTA_Info.Firelen[UpdataA.W25Q64_BlockNum] = 0;  											// 重置程序长度
                W25Q64_Erase64K(UpdataA.W25Q64_BlockNum);  													// 擦除外部Flash对应块
                printf("通过XMODEM协议向W25Q64下载APP，bin文件，第%d个块\r\n", UpdataA.W25Q64_BlockNum);
                BootStaFlag &= ~CMD_5_FLAG;  																// 清除命令5标志
            }else{
                printf("编号错误");
            }
        }else{
            printf("数据长度错误");    
        }
    }
    /* 情况5：正在处理命令[6]，等待用户输入要使用的外部Flash块编号 */
    else if(BootStaFlag & CMD_6_FLAG){
        if(len == 1){
            /* 检查输入的块编号是否在1~9范围内 */
            if((data[0] >= 0x31) && (data[0] <= 0x39)){
                UpdataA.W25Q64_BlockNum = data[0] - 0x30;  // 转换为数值型块编号
                BootStaFlag |= UPDATA_A_FLAG;  // 设置更新A区标志
                BootStaFlag &= ~CMD_6_FLAG;  // 清除命令6标志
            }else{
                printf("编号错误");
            }
        }else{
            printf("数据长度错误");    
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
void MSR_SP(uint32_t addr){
    (void)addr;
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
 * @see load_a - 应用程序入口函数指针类型定义
 */
void LOAD_A(uint32_t addr){
    /* 验证应用程序栈顶地址的有效性 */
    /* STM32F103C8T6的RAM地址范围是0x20000000-0x20004FFFF（20KB） */
    if( (*(uint32_t *)addr >= 0x20000000) && (*(uint32_t *)addr <= 0x20004FFFF))
    { 
        /* 设置应用程序的主堆栈指针(MSP) */
        MSR_SP(*(uint32_t *)addr);          // 将应用程序的栈顶地址写入MSR寄存器
        
        /* 获取应用程序的入口地址并转换为函数指针 */
        /* 应用程序的入口地址位于栈顶地址+4的位置（向量表的第二项） */
        load_A = (load_a)*(uint32_t *)(addr + 4);
        
        /* 关闭全局中断，防止跳转过程中被中断干扰 */
        __disable_irq();
        
        /* 清理Bootloader使用的外设资源，避免与应用程序冲突 */
        Bootloader_Clear();   

        /* 跳转到应用程序执行 */
        load_A();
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
void Bootloader_Clear(void)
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

/**
 * @brief Xmodem协议CRC16校验值计算函数
 * @note 实现了Xmodem协议中使用的CRC16校验算法，用于验证数据传输的完整性
 * @param data 指向待计算CRC校验值的数据缓冲区的指针
 * @param len 待计算CRC校验值的数据长度（字节数）
 * @retval uint16_t 计算得到的16位CRC校验值
 * @details 该函数使用以下CRC16参数配置：
 *          - 多项式：0x1021 (CRC-CCITT)
 *          - 初始值：0x0000
 *          - 输入数据：不反转
 *          - 输出结果：不反转
 *          - 无校验结果异或
 * @warning 1. 确保输入的data指针有效且指向足够长度的内存区域
 *          2. 确保len参数正确反映数据的实际长度
 * @see BootLoader_Event() - 在Xmodem数据传输中使用此函数进行CRC校验
 */
uint16_t Xmodem_CRC16(uint8_t *data,uint16_t len){
	uint8_t i;                        /* 位循环计数器 */
	uint16_t Crcinit = 0x0000;        /* CRC初始值 */
	uint16_t Crcipoly = 0x1021;       /* CRC多项式(0x1021表示x^16 + x^12 + x^5 + 1) */
	
	/* 遍历数据缓冲区中的每个字节 */
	while(len--){
		/* 将当前字节左移8位后与CRC当前值进行异或运算 */
		Crcinit = (*data << 8 )^Crcinit;
		
		/* 对当前字节的每一位进行处理 */
		for(i = 0;i < 8;i++){
			/* 如果CRC的最高位为1，则左移后与多项式异或 */
			if(Crcinit & 0x8000)
				Crcinit = (Crcinit << 1) ^ Crcipoly;
			/* 否则仅左移一位 */
			else
				Crcinit = (Crcinit << 1);
		}
		
		/* 指向下一个字节 */
		data++;
	}
	
	/* 返回计算得到的CRC16校验值 */
	return Crcinit;
}