/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2023 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f1xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "stm32f1xx_hal.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "stdint.h"
 
/* ==================== STM32F1 Flash 存储器配置 ==================== */
/* Flash 起始地址: STM32F1 系列芯片的 Flash 从 0x08000000 开始 */
#define     ST32F1_FLASH_SADDR            0x08000000    // STM32F1 Flash起始地址
/* Flash 页面大小: STM32F1 每个页面为 1KB (1024字节) */
#define     ST32F1_PAGE_SIZE              1024          // Flash页面大小(字节)
/* Flash 总页数: STM32F103 系列通常有 64 页 (共 64KB) */
#define     ST32F1_PAGE_NUM               64            // Flash总页数
/* B区(旧程序区)页数: 用于存储旧的应用程序,共28页(28KB) */
#define     ST32F1_B_PAGE_NUM             28            // Flash B区(旧程序)页数
/* A区(新程序区)页数: 用于存储升级的新应用程序,36页(36KB) */
#define     ST32F1_A_PAGE_NUM             ST32F1_PAGE_NUM - ST32F1_B_PAGE_NUM    // Flash A区(新程序)页数
/* A区起始页号: B区后面的页面即为A区起始页(第28页) */
#define     ST32F1_A_START_PAGE            ST32F1_B_PAGE_NUM    // Flash A区起始页号
/* A区起始地址: 计算公式: 起始地址 + 页号 * 页面大小 */
#define     ST32F1_A_START_ADDR           ST32F1_FLASH_SADDR + ST32F1_A_START_PAGE * ST32F1_PAGE_SIZE    // Flash A区起始地址
 
 
/* ==================== OTA 升级状态标志位 ==================== */
/* A区升级标志: 置1表示A区有新程序需要更新 */
#define     UPDATA_A_FLAG                 0x00000001    // A区升级数据标志
/* XMODEM传输开始标志: 置1表示开始XMODEM传输(请求发送文件) */
#define     IAP_XMODEMC_FLAG              0x00000002    // XMODEM传输开始标志
/* XMODEM数据传输标志: 置1表示正在接收XMODEM数据块 */
#define     IAP_XMODEMD_FLAG              0x00000004    // XMODEM数据传输标志
/* 版本号设置标志: 置1表示已设置目标固件版本号 */
#define     SET_VERSION_FLAG              0x00000008    // 版本号设置标志
/* 命令5标志: 用于XMODEM协议中的特定控制命令 */
#define     CMD_5_FLAG                    0x00000010    // 命令5标志
/* 命令5 XMODEM标志: XMODEM协议扩展命令5 */
#define     CMD5_XMODEM_FLAG              0x00000020    // 命令5 XMODEM标志
/* 命令6标志: 用于XMODEM协议中的特定控制命令 */
#define     CMD_6_FLAG                    0x00000040    // 命令6标志



#define 	 OTA_SET_FLAG    		0xAABB1122  /* OTA升级标志: 0xAA='\xAA', 0xBB='\xBB', 0x11=DC1, 0x22='"' - 用于标记OTA配置已设置 */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/

/* USER CODE BEGIN Private defines */


/* USER CODE BEGIN Private defines */

/* USER CODE BEGIN Private defines */

/* ==================== OTA Information Control Block ==================== */
/**
 * @brief OTA information control block
 * @details Stores OTA upgrade configuration and status data, including upgrade flag,
 *          partition sizes, and version number
 */
typedef struct{
    uint32_t OTA_flag;          // OTA configuration valid flag: 0xAABB1122 indicates config is set
    uint32_t Firelen[11];       // Firmware size array: Firelen[0] stores total firmware size
    uint8_t OTA_ver[32];        // OTA target version string
}OTA_InfoCB;                    // OTA information control block

#define OTA_INFOCB_SIZE   sizeof(OTA_InfoCB)    // OTA info structure size

/* ==================== A区 Upgrade Data Control Block ==================== */
/**
 * @brief A区 upgrade data control block
 * @details Stores temporary data during upgrade process, including receive buffer,
 *          Flash write status, and XMODEM protocol state
 */
typedef struct{
    uint8_t UpDatabuff[ST32F1_PAGE_SIZE];    // Data receive buffer (page-aligned for Flash write)
    uint32_t W25Q64_BlockNum;                // W25Q64 block number for external Flash storage
    uint32_t XmodemTimer;                    // XMODEM transfer timer (unit: tick/10ms)
    uint32_t XmodemNum;                      // XMODEM block counter
    uint32_t XmodemCRC;                      // XMODEM CRC checksum for 128-byte data block
}UpDataA_CB;                               // A区 upgrade data control block

extern OTA_InfoCB OTA_Info;
extern UpDataA_CB UpdataA;
extern uint32_t BootStaFlag;
/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */