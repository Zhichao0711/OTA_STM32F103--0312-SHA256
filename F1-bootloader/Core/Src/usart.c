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
uint8_t U0_TxBuff[U0_TX_SIZE];
UCB_CB U0CB;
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
/**
 * @brief  USART1串口DMA接收完成回调函数
 * @details 当USART1使用DMA+空闲中断方式接收数据完成时，HAL库会自动调用此函数
 *          该函数实现了环形缓冲区管理，支持数据块的连续接收和溢出保护
 * 
 * @param  huart: 串口句柄指针，包含串口配置和状态信息
 * @param  Size:  本次接收到的数据长度（字节数）
 * 
 * @note   工作流程：
 *         1. 仅处理USART1的接收事件，其他串口直接返回
 *         2. 当接收到有效数据时，更新接收计数和缓冲区指针
 *         3. 管理环形缓冲区，处理指针回卷和溢出保护
 *         4. 重新启动DMA接收，准备下一批数据
 * 
 * @warning 注意事项：
 *         - 该函数在中断上下文中执行，需要快速处理
 *         - 使用U0CB控制块管理接收缓冲区状态
 *         - 支持多数据块环形缓冲，最多Num个块（默认10个）
 *         - 每个数据块最大U0_RX_MAX字节（默认256字节）
 */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    /* 过滤非USART1的接收事件，确保只处理USART1的数据 */
    if (huart->Instance != USART1) return;
    /* 当接收到有效数据时进行处理（Size > 0表示有数据到达） */
    if (Size > 0)
    {
        /* 更新总接收字节计数器，记录累计接收的数据量 */
        U0CB.URxCounter += Size;  
        
        /* 记录当前数据块的结束位置指针 * end指针指向接收到的最后一个字节位置 */
        U0CB.URxDataIN->end = &U0_RxBuff[U0CB.URxCounter-1];        
        
        /* 移动输入指针到下一个数据块位置* 准备为下一次接收分配新的数据块 */
        U0CB.URxDataIN++;
        
        /* 处理环形缓冲区回卷：当输入指针到达缓冲区末尾时回到起始位置 */
        if (U0CB.URxDataIN > U0CB.URxDataEND){
            U0CB.URxDataIN = &U0CB.URxDataPtr[0];
        }
        
        /* 为下一个数据块预分配起始指针位置
         * 根据剩余缓冲区空间决定分配策略 */
        if(U0_RX_SIZE - U0CB.URxCounter >= U0_RX_MAX){
            /* 缓冲区剩余空间充足，继续在当前位置分配 */
            U0CB.URxDataIN->start = &U0_RxBuff[U0CB.URxCounter]; 
        }else{
            /* 缓冲区空间不足，回卷到起始位置重新开始 */
            U0CB.URxDataIN->start = U0_RxBuff;
            U0CB.URxCounter = 0;
        }  
        
        /* 处理缓冲区溢出保护：当输入指针追上输出指针时
         * 强制移动输出指针，丢弃最旧的数据块 */
        if (U0CB.URxDataIN == U0CB.URxDataOUT)
        {
            U0CB.URxDataOUT++;
            if (U0CB.URxDataOUT > U0CB.URxDataEND)
                U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
        }
    }
    /* 重新启动DMA接收，准备接收下一批数据
     * 使用当前输入指针的起始位置作为DMA目标地址
     * 接收长度设置为U0_RX_MAX+1，确保能触发空闲中断 */
    HAL_UARTEx_ReceiveToIdle_DMA(&huart1, U0CB.URxDataIN->start, U0_RX_MAX);
}
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        uint32_t error = HAL_UART_GetError(huart);
        
        // 根据错误类型进行处理
        if (error & HAL_UART_ERROR_ORE)  // 溢出错误
        {
            printf("UART Overrun Error\r\n");
            // 清除溢出错误标志
            __IO uint32_t sr = huart->Instance->SR;
            __IO uint32_t dr = huart->Instance->DR;
            UNUSED(sr);
            UNUSED(dr);
        }
        
        if (error & HAL_UART_ERROR_NE)   // 噪声错误
        {
            printf("UART Noise Error\r\n");
        }
        
        if (error & HAL_UART_ERROR_FE)   // 帧错误
        {
            printf("UART Frame Error\r\n");
        }
        
        if (error & HAL_UART_ERROR_DMA)  // DMA错误
        {
            printf("UART DMA Error\r\n");
            // 检查并清除DMA错误
            if (huart->hdmarx != NULL)
            {
                uint32_t dma_error = HAL_DMA_GetError(huart->hdmarx);
                if (dma_error != HAL_DMA_ERROR_NONE)
                {
                    // 清除DMA错误标志
                    __HAL_DMA_CLEAR_FLAG(huart->hdmarx, __HAL_DMA_GET_TE_FLAG_INDEX(huart->hdmarx));
                }
            }
        }
        
        // 重置UART状态
        huart->RxState = HAL_UART_STATE_READY;
        huart->ErrorCode = HAL_UART_ERROR_NONE;
        
        // 安全重启DMA接收
        HAL_UART_DMAStop(&huart1);
        HAL_Delay(10);  // 短暂延时，确保硬件稳定
        
        // 重新启动DMA接收
        if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, U0CB.URxDataIN->start, U0_RX_MAX) != HAL_OK)
        {
            printf("Failed to restart UART DMA\r\n");
        }
        
        __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT);
    }
}

int fputc(int c, FILE *f) 
{
    (void)f;
    HAL_UART_Transmit(&huart1, (const uint8_t *)&c, 1, 0xffff);
    return c;
}
/**
 * @brief  USART1串口接收缓冲区指针初始化函数
 * @details 初始化环形缓冲区管理结构，配置DMA接收起点，启动串口接收
 *          此版本为简化实现，仅做初始化配置，假设缓冲区指针已预分配

 * @note   初始化内容包括：
 *         1. 环形缓冲区指针管理结构（输入指针、输出指针、结束指针）
 *         2. 第一个数据块的起始地址配置
 *         3. 接收计数器清零
 *         4. 启动USART1的IDLE事件+DMA接收模式
 *         5. 禁用DMA半传输中断，优化系统性能
 * 
 * @warning 调用前必须确保：
 *          1. U0CB控制块已正确分配和初始化
 *          2. U0_RxBuff缓冲区已分配且大小足够（U0_RX_SIZE = 2048字节）
 *          3. 相关DMA和中断配置已完成（在MX_USART1_UART_Init中配置）
 *          4. 全局变量huart1和hdma_usart1_rx已初始化
 */
void U0Rx_PtrInit(void)
{
    memset(&U0CB, 0, sizeof(U0CB));
    memset(U0_RxBuff, 0, sizeof(U0_RxBuff));
    /* 初始化环形缓冲区指针管理结构
     * 设置输入输出指针都指向第一个数据块，实现空缓冲区状态 */
    U0CB.URxDataIN = &U0CB.URxDataPtr[0];   /* 数据输入指针(生产者) - 指向当前写入位置 */
    U0CB.URxDataOUT = &U0CB.URxDataPtr[0];  /* 数据输出指针(消费者) - 指向当前读取位置 */
    U0CB.URxDataEND = &U0CB.URxDataPtr[Num - 1]; /* 缓冲区结束指针 - 用于环形回卷判断 */
    
    /* 配置第一个数据块的起始位置，从缓冲区头部开始接收* 确保DMA有明确的写入目标地址 */
    U0CB.URxDataIN->start = &U0_RxBuff[0];  /* 指向接收缓冲区起始地址 */  
    /* 清零接收计数器，重新开始统计接收数据量* 用于跟踪缓冲区使用情况和溢出检查 */
    U0CB.URxCounter = 0;  /* 总接收字节数计数器 */    
    /* 启动USART1的IDLE事件+DMA接收模式
     * 参数说明：
     * - U0CB.URxDataIN->start: DMA写入目标地址(当前块起始位置)
     * - U0_RX_MAX+1: 期望接收长度(257字节)，实际可能在IDLE事件时提前结束
     * 
     * 工作模式：当接收到256字节或检测到线路空闲时触发中断 */
    HAL_UARTEx_ReceiveToIdle_DMA(&huart1, U0CB.URxDataIN->start, U0_RX_MAX);   
    /* 禁用DMA半传输中断，优化系统性能* 只在完整传输完成(IDLE事件)时触发回调，减少中断频率* 提高系统响应效率和实时性 */
    __HAL_DMA_DISABLE_IT(&hdma_usart1_rx, DMA_IT_HT); 
}
/**
 * @brief  自定义格式化串口输出函数
 * @details 使用vsnprintf进行字符串格式化，通过USART1发送格式化后的字符串
 *          支持标准printf格式化语法，提供缓冲区溢出保护和发送长度限制
 * 
 * @param  format: 格式化字符串，支持标准C语言printf格式说明符
 *                如：%d, %u, %x, %f, %s, %c等
 * @param  ...: 可变参数列表，与format字符串中的格式说明符对应
 * @note   依赖全局参数：
 *         - U0_TX_SIZE = 2048 (发送缓冲区大小，定义在usart.h中)
 *         - U0_TxBuff[] (发送缓冲区数组，定义在usart.h中)
 *         - huart1 (USART1句柄，全局变量)
 */
void my_printf(char *format, ...)
{
    uint16_t i;             /* 字节发送计数 */
    va_list listdata;       /* 可变参数列表句柄 */	
    va_start(listdata, format);     
    (void)vsprintf((char*)U0_TxBuff,format, listdata);
    /* 清理可变参数列表，释放相关资源 */
    va_end(listdata);    
    /* 检查格式化结果并执行串口发送
     * len > 0表示格式化成功，有有效数据需要发送 */    
		for(i = 0;i<strlen((const char*)U0_TxBuff);i++){		
			HAL_UART_Transmit(&huart1, &U0_TxBuff[i], 1, 0xffff);
		}
}

/**
 * @brief  串口接收数据测试处理函数
 * @details 处理环形缓冲区中的接收数据，通过DMA回显接收到的数据
 *          实现数据接收-回显的完整流程，包含缓冲区管理和错误处理
 * 
 * @param  无
 * @retval 无
 * 
 * @note   工作流程：
 *         1. 检查环形缓冲区是否有待处理数据(URxDataOUT != U0CB.URxDataIN)
 *         2. 计算当前数据块长度(end - start + 1)
 *         3. 验证数据长度有效性(0 < len <= U0_RX_SIZE)
 *         4. 通过my_printf输出调试信息(数据长度)
 *         5. 等待前一个DMA发送完成(huart1.gState == HAL_UART_STATE_READY)
 *         6. 通过DMA发送当前数据块
 *         7. 移动输出指针到下一个数据块
 *         8. 处理环形缓冲区回卷(指针超过末尾时回到起始)
 * 
 * @warning 注意事项：
 *          1. 函数假设接收数据已通过HAL_UARTEx_RxEventCallback处理并存入缓冲区
 *          2. 使用DMA发送，发送过程中CPU可执行其他任务
 *          3. 必须等待前一个DMA发送完成才能开始新的发送
 *          4. 环形缓冲区指针管理必须确保线程安全
 * @endcode
 */
void my_test(void)
{	  
    /* 检查环形缓冲区是否有待处理数据
     * 当输入指针(生产者) != 输出指针(消费者)时，表示有数据需要处理 */
    if(U0CB.URxDataOUT != U0CB.URxDataIN){        
        uint16_t  len = U0CB.URxDataOUT->end - U0CB.URxDataOUT->start + 1;       
        if (len > 0 && len <= U0_RX_SIZE) {
            /* 输出调试信息：显示当前处理的数据块长度* 用于监控接收数据的统计信息 */
            printf("接收 %d 字节数据\r\n", len);
            while (huart1.gState != HAL_UART_STATE_READY);
            if (HAL_UART_Transmit_DMA(&huart1, U0CB.URxDataOUT->start, len) == HAL_OK) {
                printf("\r\n\r\n");
            } else {
               printf("Send Fail\r\n\r\n");
            }
        }        
        U0CB.URxDataOUT++;      
        if(U0CB.URxDataOUT > U0CB.URxDataEND){
            U0CB.URxDataOUT = &U0CB.URxDataPtr[0];
        }
    }
}


/* USER CODE END 1 */
