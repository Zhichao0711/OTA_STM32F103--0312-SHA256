/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    usart.h
  * @brief   This file contains all the function prototypes for
  *          the usart.c file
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
#ifndef __USART_H__
#define __USART_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* USER CODE BEGIN Includes */
#include <stdio.h>
#include "stdarg.h"
#include "stdint.h"
#include "string.h"        
    
#define U0_RX_SIZE  2048
#define U0_TX_SIZE  1024
#define U0_RX_MAX   512
#define Num         16
	
	
typedef struct{
    uint8_t *start;
    uint8_t *end; 
}UCB_URxBuffptr;

typedef struct{
    uint16_t URxCounter;
    UCB_URxBuffptr URxDataPtr[Num];
    UCB_URxBuffptr *volatile URxDataIN;
    UCB_URxBuffptr *volatile URxDataOUT;
    UCB_URxBuffptr *URxDataEND;        
}UCB_CB;

extern UCB_CB U0CB;
extern uint8_t U0_RxBuff[U0_RX_SIZE];
extern uint8_t U0_TxBuff[U0_TX_SIZE];
/* USER CODE END Includes */

extern UART_HandleTypeDef huart1;

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

void MX_USART1_UART_Init(void);

/* USER CODE BEGIN Prototypes */
void U0Rx_PtrInit(void);
void my_printf(char *format,...);
/* USER CODE END Prototypes */

#ifdef __cplusplus
}
#endif

#endif /* __USART_H__ */

