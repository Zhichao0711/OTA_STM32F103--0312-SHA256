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
#include "stdint.h"
#define     ST32F1_FLASH_SADDR    		0x08000000    // STM32F1 Flash起始地址
#define     ST32F1_PAGE_SIZE     		1024          // Flash页大小(字节)
#define     ST32F1_PAGE_NUM      		64            // Flash总页数
#define     ST32F1_B_PAGE_NUM    		28            // Flash B区域页数
#define     ST32F1_A_PAGE_NUM     		ST32F1_PAGE_NUM - ST32F1_B_PAGE_NUM    // Flash A区域页数
#define     ST32F1_A_START_PAGE			ST32F1_B_PAGE_NUM    // Flash A区域起始页号
#define     ST32F1_A_START_ADDR			ST32F1_FLASH_SADDR + ST32F1_A_START_PAGE * ST32F1_PAGE_SIZE    // Flash A区域起始地址

    
#define     UPDATA_A_FLAG       	0x00000001    // A区域升级标志
#define 	IAP_XMODEMC_FLAG   		0x00000002    // XMODEM校验标志
#define 	IAP_XMODEMD_FLAG   		0x00000004    // XMODEM数据标志
#define 	SET_VERSION_FLAG   		0x00000008    // 设置版本标志
#define 	CMD_5_FLAG   		    0x00000010    // 命令5标志
#define 	CMD5_XMODEM_FLAG   		0x00000020    // 命令5 XMODEM标志
#define 	CMD_6_FLAG   			0x00000040    // 命令6标志



#define 	OTA_SET_FLAG    		0xAABB1122 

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

/**
 * @brief OTA信息控制块结构体
 * @details 存储OTA升级相关信息，包括升级标志、文件长度和版本信息
 *          结构体大小设计为8字节对齐，适配AT24C02 EEPROM(每页8字节)
 */
typedef struct{
    uint32_t OTA_flag;          // OTA升级标志位，用于控制升级流程
    uint32_t Firelen[11];       // 预留OTA文件大小数组，Firelen[0]存储实际文件长度
    uint8_t OTA_ver[32];        // OTA版本信息字符串
}OTA_InfoCB;                    // OTA信息控制块类型定义
#define OTA_INFOCB_SIZE   sizeof(OTA_InfoCB)    // OTA信息块大小宏定义
    
/**
 * @brief A区域升级数据结构体
 * @details 存储升级过程中的数据缓冲和状态信息，用于Flash A区域升级
 */
typedef struct{
    uint8_t UpDatabuff[ST32F1_PAGE_SIZE];    // 升级数据缓冲区，每页数据写入Flash
    uint32_t W25Q64_BlockNum;                // W25Q64当前块编号
    uint32_t XmodemTimer;                    // Xmodem协议定时器
    uint32_t XmodemNum;                      // Xmodem数据包编号
    uint32_t XmodemCRC;                      // Xmodem CRC校验值
}UpDataA_CB;                               // A区域升级数据类型定义


extern OTA_InfoCB OTA_Info;
extern UpDataA_CB UpdataA;
extern uint32_t BootStaFlag;
/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
