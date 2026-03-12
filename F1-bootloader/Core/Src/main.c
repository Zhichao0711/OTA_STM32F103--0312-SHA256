/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "dma.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "driver_timer.h"
#include "fmc.h"
#include "w25q64.h"
#include "AT24C02.h"
#include "iic.h"
#include "boot.h"
//#include "driver_spiflash_w25q64.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
static void Main_HandlePendingAppUpdate(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/**
 * @brief OTA(空中升级)信息控制块
 * @note  存储OTA升级相关的所有信息，包括：
 *        - OTA升级标志位
 *        - 版本号信息
 *        - 固件长度和校验信息
 *        - 升级状态记录
 *        数据存储在AT24C02 EEPROM中，断电不丢失
 */
OTA_InfoCB OTA_Info;

/**
 * @brief A区固件更新控制块
 * @note  管理A区固件更新过程的专用结构体，包含：
 *        - XModem协议相关参数(定时器、包序号、CRC校验)
 *        - 数据缓冲区(用于缓存接收的固件数据)
 *        - W25Q64外部Flash块编号
 *        主要在串口IAP下载和外部Flash拷贝到A区时使用
 */
UpDataA_CB UpdataA;

/**
 * @brief Bootloader状态标志寄存器
 * @note  使用位域方式记录Bootloader当前运行状态，包括：
 *        - IAP_XMODEMC_FLAG: XModem传输控制标志
 *        - IAP_XMODEMD_FLAG: XModem数据接收标志
 *        - UPDATA_A_FLAG: A区更新进行中标志
 *        - SET_VERSION_FLAG: 版本号设置模式标志
 *        - CMD_5_FLAG: 命令5(下载到外部Flash)执行标志
 *        - CMD_6_FLAG: 命令6(使用外部Flash程序)执行标志
 *        - CMD5_XMODEM_FLAG: 下载到外部Flash的XModem标志
 *        通过位运算进行设置、清除和判断
 */
uint32_t BootStaFlag;

/**
 * @brief 将外部 Flash 中缓存的固件镜像写回到 APP A 区。
 * @note  仅在 `UPDATA_A_FLAG` 被置位时调用，执行完成后会触发复位。
 */
static void Main_HandlePendingAppUpdate(void)
{
    uint32_t page_index;
    uint32_t remaining_len;
    uint32_t image_len;

    if ((BootStaFlag & UPDATA_A_FLAG) == 0U)
    {
        return;
    }

    image_len = OTA_Info.Firelen[UpdataA.W25Q64_BlockNum];
    printf("Firmware length: %lu bytes\r\n", (unsigned long)image_len);

    if ((image_len % 4U) != 0U)
    {
        printf("Invalid firmware length\r\n");
        BootStaFlag &= ~UPDATA_A_FLAG;
        return;
    }

    ST32F1_EraseFlash(ST32F1_A_START_PAGE, ST32F1_A_PAGE_NUM);

    for (page_index = 0U; page_index < image_len / ST32F1_PAGE_SIZE; page_index++)
    {
        W25Q64_Read(UpdataA.UpDatabuff,
                    page_index * ST32F1_PAGE_SIZE + UpdataA.W25Q64_BlockNum * 64U * 1024U,
                    ST32F1_PAGE_SIZE);
        ST32F1_WriteFlash(ST32F1_A_START_ADDR + page_index * ST32F1_PAGE_SIZE,
                          (const uint32_t *)UpdataA.UpDatabuff,
                          ST32F1_PAGE_SIZE);
    }

    remaining_len = image_len % ST32F1_PAGE_SIZE;
    if (remaining_len != 0U)
    {
        W25Q64_Read(UpdataA.UpDatabuff,
                    page_index * ST32F1_PAGE_SIZE + UpdataA.W25Q64_BlockNum * 64U * 1024U,
                    (uint16_t)remaining_len);
        ST32F1_WriteFlash(ST32F1_A_START_ADDR + page_index * ST32F1_PAGE_SIZE,
                          (const uint32_t *)UpdataA.UpDatabuff,
                          (uint16_t)remaining_len);
    }

    if (UpdataA.W25Q64_BlockNum == 0U)
    {
        OTA_Info.OTA_flag = 0U;
        AT24C02_WriteOTAInfo();
    }

    printf("APP A update completed\r\n");
    NVIC_SystemReset();
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
	
  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_SPI1_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
/* USER CODE BEGIN 2 */
	IIC_Init();
	W25Q64_Init();
	U0Rx_PtrInit();
	AT24C02_ReadOTAInfo();
	BootLoader_Init();
	BootLoader_Brance();
	
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    if (U0CB.URxDataOUT != U0CB.URxDataIN)
    {
      uint16_t len = U0CB.URxDataOUT->end - U0CB.URxDataOUT->start + 1;
      BootLoader_ProcessFrame(U0CB.URxDataOUT->start, len);
      U0CB.URxDataOUT++;
      if (U0CB.URxDataOUT > U0CB.URxDataEND)
      {
        U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
      }
    }

    BootLoader_BackgroundTask();

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    Main_HandlePendingAppUpdate();
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM4 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM4) {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
