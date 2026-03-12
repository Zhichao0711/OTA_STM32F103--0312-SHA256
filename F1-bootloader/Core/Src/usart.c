/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    usart.c
  * @brief   This file provides code for the configuration
  *          of the USART instances.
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
#include "usart.h"

/* USER CODE BEGIN 0 */

uint8_t U0_RxBuff[U0_RX_SIZE];
UCB_CB U0CB;
static volatile uint32_t s_u0_rx_error_count;
static volatile uint32_t s_u0_rx_last_error;

/* Restart the USART1 DMA-to-idle receiver on the current write slot. */
static HAL_StatusTypeDef U0Rx_StartDmaReception(void);
static void U0Rx_RecoverFromError(UART_HandleTypeDef *huart, uint32_t error);

/* USER CODE END 0 */

UART_HandleTypeDef huart1;
DMA_HandleTypeDef hdma_usart1_rx;
DMA_HandleTypeDef hdma_usart1_tx;

/* USART1 init function */

void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 256000;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

void HAL_UART_MspInit(UART_HandleTypeDef* uartHandle)
{

  GPIO_InitTypeDef GPIO_InitStruct = {0};
  if(uartHandle->Instance==USART1)
  {
  /* USER CODE BEGIN USART1_MspInit 0 */

  /* USER CODE END USART1_MspInit 0 */
    /* USART1 clock enable */
    __HAL_RCC_USART1_CLK_ENABLE();

    __HAL_RCC_GPIOA_CLK_ENABLE();
    /**USART1 GPIO Configuration
    PA9     ------> USART1_TX
    PA10     ------> USART1_RX
    */
    GPIO_InitStruct.Pin = GPIO_PIN_9;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_10;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    /* USART1 DMA Init */
    /* USART1_RX Init */
    hdma_usart1_rx.Instance = DMA1_Channel5;
    hdma_usart1_rx.Init.Direction = DMA_PERIPH_TO_MEMORY;
    hdma_usart1_rx.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_usart1_rx.Init.MemInc = DMA_MINC_ENABLE;
    hdma_usart1_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart1_rx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    hdma_usart1_rx.Init.Mode = DMA_NORMAL;
    hdma_usart1_rx.Init.Priority = DMA_PRIORITY_LOW;
    if (HAL_DMA_Init(&hdma_usart1_rx) != HAL_OK)
    {
      Error_Handler();
    }

    __HAL_LINKDMA(uartHandle,hdmarx,hdma_usart1_rx);

    /* USART1_TX Init */
    hdma_usart1_tx.Instance = DMA1_Channel4;
    hdma_usart1_tx.Init.Direction = DMA_MEMORY_TO_PERIPH;
    hdma_usart1_tx.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_usart1_tx.Init.MemInc = DMA_MINC_ENABLE;
    hdma_usart1_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart1_tx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    hdma_usart1_tx.Init.Mode = DMA_NORMAL;
    hdma_usart1_tx.Init.Priority = DMA_PRIORITY_LOW;
    if (HAL_DMA_Init(&hdma_usart1_tx) != HAL_OK)
    {
      Error_Handler();
    }

    __HAL_LINKDMA(uartHandle,hdmatx,hdma_usart1_tx);

    /* USART1 interrupt Init */
    HAL_NVIC_SetPriority(USART1_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
  /* USER CODE BEGIN USART1_MspInit 1 */

  /* USER CODE END USART1_MspInit 1 */
  }
}

void HAL_UART_MspDeInit(UART_HandleTypeDef* uartHandle)
{

  if(uartHandle->Instance==USART1)
  {
  /* USER CODE BEGIN USART1_MspDeInit 0 */

  /* USER CODE END USART1_MspDeInit 0 */
    /* Peripheral clock disable */
    __HAL_RCC_USART1_CLK_DISABLE();

    /**USART1 GPIO Configuration
    PA9     ------> USART1_TX
    PA10     ------> USART1_RX
    */
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_9|GPIO_PIN_10);

    /* USART1 DMA DeInit */
    HAL_DMA_DeInit(uartHandle->hdmarx);
    HAL_DMA_DeInit(uartHandle->hdmatx);

    /* USART1 interrupt Deinit */
    HAL_NVIC_DisableIRQ(USART1_IRQn);
  /* USER CODE BEGIN USART1_MspDeInit 1 */

  /* USER CODE END USART1_MspDeInit 1 */
  }
}

/* USER CODE BEGIN 1 */

/*
 * 功能: 在当前环形缓冲区写入槽上重新启动 USART1 的 DMA 空闲接收。
 * 参数: 无。
 * 返回: HAL 启动 DMA 接收的状态码。
 */
static HAL_StatusTypeDef U0Rx_StartDmaReception(void)
{
    HAL_StatusTypeDef status;

    /* 让 DMA 直接把新数据写入当前环形槽位的起始地址。 */
    status = HAL_UARTEx_ReceiveToIdle_DMA(&huart1, U0CB.URxDataIN->start, U0_RX_MAX);
    if (status == HAL_OK)
    {
        /* 半传输中断对按帧接收没有价值，关闭后可减少中断抖动。 */
        __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT);
    }

    return status;
}

/*
 * 功能: 清理 USART1 错误状态并立即恢复 DMA 接收。
 * 参数: huart - 当前 UART 句柄。
 *       error - UART 错误标志位。
 * 返回: 无。
 * 说明: 错误回调中不做阻塞打印，避免影响高速协议接收。
 */
static void U0Rx_RecoverFromError(UART_HandleTypeDef *huart, uint32_t error)
{
    if ((error & (HAL_UART_ERROR_ORE | HAL_UART_ERROR_NE | HAL_UART_ERROR_FE | HAL_UART_ERROR_PE)) != 0U)
    {
        /* 读 SR/DR 可清除 ORE、FE、NE、PE 等串口硬件错误锁存状态。 */
        __IO uint32_t sr = huart->Instance->SR;
        __IO uint32_t dr = huart->Instance->DR;
        UNUSED(sr);
        UNUSED(dr);
    }

    if (((error & HAL_UART_ERROR_DMA) != 0U) && (huart->hdmarx != NULL))
    {
        /* DMA 传输错误单独清标志，避免接收通道停在错误态。 */
        __HAL_DMA_CLEAR_FLAG(huart->hdmarx, __HAL_DMA_GET_TE_FLAG_INDEX(huart->hdmarx));
    }

    /* 停止旧 DMA 会话并重置 HAL 状态机，然后马上恢复接收。 */
    (void)HAL_UART_DMAStop(huart);
    huart->RxState = HAL_UART_STATE_READY;
    huart->ErrorCode = HAL_UART_ERROR_NONE;
    (void)U0Rx_StartDmaReception();
}

/*
 * 功能: 处理 USART1 空闲中断触发的 DMA 接收完成事件。
 * 参数: huart - 当前 UART 句柄。
 *       Size - 本次 DMA 接收到的字节数。
 * 返回: 无。
 * 说明: 函数会推进环形缓冲区指针，并为下一次接收重新挂载 DMA。
 */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart->Instance != USART1)
    {
        return;
    }

    if (Size > 0U)
    {
        /* 记录本段数据长度，并为当前槽位写入结束地址。 */
        U0CB.URxCounter += Size;
        U0CB.URxDataIN->end = &U0_RxBuff[U0CB.URxCounter - 1U];
        U0CB.URxDataIN++;

        if (U0CB.URxDataIN > U0CB.URxDataEND)
        {
            /* 环形描述符用完后回绕到起始槽位继续复用。 */
            U0CB.URxDataIN = &U0CB.URxDataPtr[0];
        }

        if ((U0_RX_SIZE - U0CB.URxCounter) >= U0_RX_MAX)
        {
            /* 当前缓冲区尾部空间足够时，下一帧继续顺序写入。 */
            U0CB.URxDataIN->start = &U0_RxBuff[U0CB.URxCounter];
        }
        else
        {
            /* 尾部空间不足一个 DMA 窗口时，回到缓冲区起点重新接收。 */
            U0CB.URxDataIN->start = U0_RxBuff;
            U0CB.URxCounter = 0U;
        }

        if (U0CB.URxDataIN == U0CB.URxDataOUT)
        {
            /* 若生产者追上消费者，则丢弃最旧槽位，避免指针重叠。 */
            U0CB.URxDataOUT++;
            if (U0CB.URxDataOUT > U0CB.URxDataEND)
            {
                U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
            }
        }
    }

    (void)U0Rx_StartDmaReception();
}

/*
 * 功能: 处理 USART1 的串口或 DMA 错误，并记录错误状态。
 * 参数: huart - 当前 UART 句柄。
 * 返回: 无。
 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    uint32_t error;

    if (huart->Instance != USART1)
    {
        return;
    }

    error = HAL_UART_GetError(huart);
    if (error == HAL_UART_ERROR_NONE)
    {
        return;
    }

    /* 记录最近一次错误码和累计次数，便于后续调试定位。 */
    s_u0_rx_last_error = error;
    s_u0_rx_error_count++;
    U0Rx_RecoverFromError(huart, error);
}

/*
 * 功能: 重定向标准库单字符输出到 USART1。
 * 参数: c - 待输出的单个字符。
 *       f - 标准库文件句柄，占位使用。
 * 返回: 标准库约定的已输出字符值。
 */
int fputc(int c, FILE *f)
{
    (void)f;
    /* printf 最终退化为阻塞发送单字节，保证菜单和协议回显顺序稳定。 */
    HAL_UART_Transmit(&huart1, (const uint8_t *)&c, 1U, 0xFFFFU);
    return c;
}

/*
 * 功能: 初始化串口接收环形缓冲区，并启动首个 DMA 接收。
 * 参数: 无。
 * 返回: 无。
 */
void U0Rx_PtrInit(void)
{
    /* 先清空控制块和物理缓冲区，再重建环形描述符初始状态。 */
    memset(&U0CB, 0, sizeof(U0CB));
    memset(U0_RxBuff, 0, sizeof(U0_RxBuff));

    U0CB.URxDataIN = &U0CB.URxDataPtr[0];
    U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
    U0CB.URxDataEND = &U0CB.URxDataPtr[Num - 1];
    U0CB.URxDataIN->start = &U0_RxBuff[0];
    U0CB.URxCounter = 0U;

    /* 把第一段 DMA 接收挂到缓冲区起始位置。 */
    (void)U0Rx_StartDmaReception();
}

/* USER CODE END 1 */
