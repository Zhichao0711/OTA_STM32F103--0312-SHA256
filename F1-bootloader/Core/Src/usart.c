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

/* Restart the USART1 DMA-to-idle receiver on the current write slot. */
static HAL_StatusTypeDef U0Rx_StartDmaReception(void);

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

/* Restart the USART1 DMA-to-idle receiver on the current write slot. */
static HAL_StatusTypeDef U0Rx_StartDmaReception(void)
{
    HAL_StatusTypeDef status;

    status = HAL_UARTEx_ReceiveToIdle_DMA(&huart1, U0CB.URxDataIN->start, U0_RX_MAX);
    if (status == HAL_OK)
    {
        __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT);
    }

    return status;
}

/* Capture one DMA frame, advance the ring buffer, and arm the next transfer. */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart->Instance != USART1)
    {
        return;
    }

    if (Size > 0U)
    {
        U0CB.URxCounter += Size;
        U0CB.URxDataIN->end = &U0_RxBuff[U0CB.URxCounter - 1U];
        U0CB.URxDataIN++;

        if (U0CB.URxDataIN > U0CB.URxDataEND)
        {
            U0CB.URxDataIN = &U0CB.URxDataPtr[0];
        }

        if ((U0_RX_SIZE - U0CB.URxCounter) >= U0_RX_MAX)
        {
            U0CB.URxDataIN->start = &U0_RxBuff[U0CB.URxCounter];
        }
        else
        {
            U0CB.URxDataIN->start = U0_RxBuff;
            U0CB.URxCounter = 0U;
        }

        if (U0CB.URxDataIN == U0CB.URxDataOUT)
        {
            U0CB.URxDataOUT++;
            if (U0CB.URxDataOUT > U0CB.URxDataEND)
            {
                U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
            }
        }
    }

    (void)U0Rx_StartDmaReception();
}

/* Recover the UART/DMA state after line or DMA errors on USART1. */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    uint32_t error;

    if (huart->Instance != USART1)
    {
        return;
    }

    error = HAL_UART_GetError(huart);

    if ((error & HAL_UART_ERROR_ORE) != 0U)
    {
        __IO uint32_t sr = huart->Instance->SR;
        __IO uint32_t dr = huart->Instance->DR;
        UNUSED(sr);
        UNUSED(dr);
        printf("UART Overrun Error\r\n");
    }

    if ((error & HAL_UART_ERROR_NE) != 0U)
    {
        printf("UART Noise Error\r\n");
    }

    if ((error & HAL_UART_ERROR_FE) != 0U)
    {
        printf("UART Frame Error\r\n");
    }

    if ((error & HAL_UART_ERROR_DMA) != 0U)
    {
        printf("UART DMA Error\r\n");
        if (huart->hdmarx != NULL)
        {
            __HAL_DMA_CLEAR_FLAG(huart->hdmarx, __HAL_DMA_GET_TE_FLAG_INDEX(huart->hdmarx));
        }
    }

    huart->RxState = HAL_UART_STATE_READY;
    huart->ErrorCode = HAL_UART_ERROR_NONE;

    HAL_UART_DMAStop(&huart1);
    HAL_Delay(10);
    if (U0Rx_StartDmaReception() != HAL_OK)
    {
        printf("Failed to restart UART DMA\r\n");
    }
}

/* Redirect libc character output to USART1 so printf works in the bootloader. */
int fputc(int c, FILE *f)
{
    (void)f;
    HAL_UART_Transmit(&huart1, (const uint8_t *)&c, 1U, 0xFFFFU);
    return c;
}

/* Initialize the receive ring buffer and start the first DMA frame capture. */
void U0Rx_PtrInit(void)
{
    memset(&U0CB, 0, sizeof(U0CB));
    memset(U0_RxBuff, 0, sizeof(U0_RxBuff));

    U0CB.URxDataIN = &U0CB.URxDataPtr[0];
    U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
    U0CB.URxDataEND = &U0CB.URxDataPtr[Num - 1];
    U0CB.URxDataIN->start = &U0_RxBuff[0];
    U0CB.URxCounter = 0U;

    (void)U0Rx_StartDmaReception();
}

/* USER CODE END 1 */
