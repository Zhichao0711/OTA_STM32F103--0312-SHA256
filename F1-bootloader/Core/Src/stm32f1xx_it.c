/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    stm32f1xx_it.c
  * @brief   Interrupt Service Routines.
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
#include "stm32f1xx_it.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "usart.h"
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN TD */

/* USER CODE END TD */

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
/* USER CODE BEGIN PFP */
static void uart_print_fault_reason(uint32_t cfsr, uint32_t hfsr);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/* External variables --------------------------------------------------------*/
extern DMA_HandleTypeDef hdma_usart1_rx;
extern DMA_HandleTypeDef hdma_usart1_tx;
extern UART_HandleTypeDef huart1;
extern TIM_HandleTypeDef htim4;

/* USER CODE BEGIN EV */

/*
 * 功能: 在汇编入口中取得故障发生时使用的栈指针，并转入 C 处理函数。
 * 参数: 无。
 * 返回: 无。
 */
__asm void HardFault_Handler(void)
{
    IMPORT HardFault_C_Handler  // 导入 C 级故障处理函数
    TST    lr, #4               // 判断异常前使用的是 MSP 还是 PSP
    ITE    EQ
    MRSEQ  r0, MSP              // EQ: 使用主栈指针
    MRSNE  r0, PSP              // NE: 使用进程栈指针
    B      HardFault_C_Handler  // 把栈帧地址作为参数传给 C 函数
}
/*
 * 功能: 保存 HardFault 现场寄存器，并输出故障诊断信息。
 * 参数: hardfault_args - HardFault 现场栈帧指针。
 * 返回: 无。
 * 说明: 函数会尽量把关键信息打印到串口，便于快速定位异常地址。
 */
void HardFault_C_Handler(uint32_t *hardfault_args)
{
    /* 按 Cortex-M 异常栈帧顺序提取故障现场寄存器。 */
    uint32_t stacked_r0   = hardfault_args[0];
    uint32_t stacked_r1   = hardfault_args[1];
    uint32_t stacked_r2   = hardfault_args[2];
    uint32_t stacked_r3   = hardfault_args[3];
    uint32_t stacked_r12  = hardfault_args[4];
    uint32_t stacked_lr   = hardfault_args[5];
    uint32_t stacked_pc   = hardfault_args[6];
    uint32_t stacked_psr  = hardfault_args[7];

    /* 用静态结构保存故障快照，方便停机后在调试器里直接查看。 */
    static struct {
        uint32_t r0, r1, r2, r3, r12, lr, pc, psr;
        uint32_t cfsr, hfsr, mmfar, bfar, afsr;
        uint8_t printf_ok;
    } fault_info = {0};

    fault_info.r0  = stacked_r0;
    fault_info.r1  = stacked_r1;
    fault_info.r2  = stacked_r2;
    fault_info.r3  = stacked_r3;
    fault_info.r12 = stacked_r12;
    fault_info.lr  = stacked_lr;
    fault_info.pc  = stacked_pc;
    fault_info.psr = stacked_psr;

    /* 同步保存系统控制块中的故障状态寄存器。 */
    fault_info.cfsr  = SCB->CFSR;
    fault_info.hfsr  = SCB->HFSR;
    fault_info.mmfar = SCB->MMFAR;
    fault_info.bfar  = SCB->BFAR;
    fault_info.afsr  = SCB->AFSR;
    fault_info.printf_ok = 0U;

    /* 先把关键信息拼成一段文本，再统一输出到串口。 */
    char buffer[256];
    snprintf(buffer, sizeof(buffer),
        "\r\n"
        "========== HARD FAULT ==========\r\n"
        "PC  = 0x%08lX (fault address)\r\n"
        "LR  = 0x%08lX (return address)\r\n"
        "CFSR= 0x%08lX (configurable fault)\r\n"
        "HFSR= 0x%08lX (hard fault status)\r\n"
        "R0  = 0x%08lX\r\n"
        "R1  = 0x%08lX\r\n"
        "R2  = 0x%08lX\r\n"
        "R3  = 0x%08lX\r\n"
        "R12 = 0x%08lX\r\n"
        "PSR = 0x%08lX\r\n"
        "--------------------------------\r\n",
        fault_info.pc, fault_info.lr, fault_info.cfsr, fault_info.hfsr,
        fault_info.r0, fault_info.r1, fault_info.r2, fault_info.r3,
        fault_info.r12, fault_info.psr
    );

    printf("%s", buffer);
    fault_info.printf_ok = 1U;

    /* 再输出按位解析后的故障原因，帮助定位具体异常类型。 */
    uart_print_fault_reason(fault_info.cfsr, fault_info.hfsr);

    /* 触发断点并停在死循环中，方便接上调试器查看现场。 */
    __asm volatile("BKPT #0");
    while (1)
    {
        /* 如需板上提示，可在这里补充 LED 翻转等最小化动作。 */
    }
}
/*
 * 功能: 根据 CFSR 和 HFSR 的位定义输出故障原因分析。
 * 参数: cfsr - 可配置故障状态寄存器值。
 *       hfsr - HardFault 状态寄存器值。
 * 返回: 无。
 */
static void uart_print_fault_reason(uint32_t cfsr, uint32_t hfsr)
{
    printf("---- Fault Decode ----\r\n");

    /* 先解析 CFSR 中最常见的访存和堆栈故障位。 */
    if ((cfsr & (1UL << 0)) != 0U)  printf("  [X] IACCVIOL: instruction access violation.\r\n");
    if ((cfsr & (1UL << 1)) != 0U)  printf("  [X] DACCVIOL: data access violation.\r\n");
    if ((cfsr & (1UL << 3)) != 0U)  printf("  [X] MUNSTKERR: unstacking from exception failed.\r\n");
    if ((cfsr & (1UL << 4)) != 0U)  printf("  [X] MSTKERR: stacking for exception entry failed.\r\n");
    if ((cfsr & (1UL << 7)) != 0U)  printf("  [X] MMARVALID: MMFAR holds a valid fault address.\r\n");
    if ((cfsr & (1UL << 8)) != 0U)  printf("  [X] IBUSERR: instruction bus error.\r\n");
    if ((cfsr & (1UL << 9)) != 0U)  printf("  [X] PRECISERR: precise data bus error.\r\n");
    if ((cfsr & (1UL << 10)) != 0U) printf("  [X] IMPRECISERR: imprecise data bus error.\r\n");
    if ((cfsr & (1UL << 11)) != 0U) printf("  [X] UNSTKERR: bus fault on exception return.\r\n");
    if ((cfsr & (1UL << 12)) != 0U) printf("  [X] STKERR: bus fault on exception entry.\r\n");
    if ((cfsr & (1UL << 15)) != 0U) printf("  [X] BFARVALID: BFAR holds a valid fault address.\r\n");
    if ((cfsr & (1UL << 16)) != 0U) printf("  [X] UNDEFINSTR: undefined instruction.\r\n");
    if ((cfsr & (1UL << 17)) != 0U) printf("  [X] INVSTATE: invalid EPSR or execution state.\r\n");
    if ((cfsr & (1UL << 18)) != 0U) printf("  [X] INVPC: invalid exception return address.\r\n");
    if ((cfsr & (1UL << 19)) != 0U) printf("  [X] NOCP: coprocessor access fault.\r\n");
    if ((cfsr & (1UL << 24)) != 0U) printf("  [X] UNALIGNED: unaligned memory access.\r\n");
    if ((cfsr & (1UL << 25)) != 0U) printf("  [X] DIVBYZERO: divide by zero.\r\n");

    /* 再输出 HFSR 的总线升级信息，判断是否为被强制升级的 HardFault。 */
    if ((hfsr & (1UL << 30)) != 0U) printf("  [X] FORCED: configurable fault escalated to HardFault.\r\n");
    if ((hfsr & (1UL << 31)) != 0U) printf("  [X] DEBUGEVT: debug event triggered HardFault.\r\n");

    printf("Check PC/LR with the map file or debugger to locate the failing code path.\r\n");
}
/* USER CODE END EV */

/******************************************************************************/
/*           Cortex-M3 Processor Interruption and Exception Handlers          */
/******************************************************************************/
/**
  * @brief This function handles Non maskable interrupt.
  */
void NMI_Handler(void)
{
  /* USER CODE BEGIN NonMaskableInt_IRQn 0 */

  /* USER CODE END NonMaskableInt_IRQn 0 */
  /* USER CODE BEGIN NonMaskableInt_IRQn 1 */
  while (1)
  {
  }
  /* USER CODE END NonMaskableInt_IRQn 1 */
}

/**
  * @brief This function handles Hard fault interrupt.
  */
//void HardFault_Handler(void)
//{
//  /* USER CODE BEGIN HardFault_IRQn 0 */

//  /* USER CODE END HardFault_IRQn 0 */
//  while (1)
//  {
//    /* USER CODE BEGIN W1_HardFault_IRQn 0 */
//    /* USER CODE END W1_HardFault_IRQn 0 */
//  }
//}

/**
  * @brief This function handles Memory management fault.
  */
void MemManage_Handler(void)
{
  /* USER CODE BEGIN MemoryManagement_IRQn 0 */

  /* USER CODE END MemoryManagement_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_MemoryManagement_IRQn 0 */
    /* USER CODE END W1_MemoryManagement_IRQn 0 */
  }
}

/**
  * @brief This function handles Prefetch fault, memory access fault.
  */
void BusFault_Handler(void)
{
  /* USER CODE BEGIN BusFault_IRQn 0 */

  /* USER CODE END BusFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_BusFault_IRQn 0 */
    /* USER CODE END W1_BusFault_IRQn 0 */
  }
}

/**
  * @brief This function handles Undefined instruction or illegal state.
  */
void UsageFault_Handler(void)
{
  /* USER CODE BEGIN UsageFault_IRQn 0 */

  /* USER CODE END UsageFault_IRQn 0 */
  while (1)
  {
    /* USER CODE BEGIN W1_UsageFault_IRQn 0 */
    /* USER CODE END W1_UsageFault_IRQn 0 */
  }
}

/**
  * @brief This function handles System service call via SWI instruction.
  */
void SVC_Handler(void)
{
  /* USER CODE BEGIN SVCall_IRQn 0 */

  /* USER CODE END SVCall_IRQn 0 */
  /* USER CODE BEGIN SVCall_IRQn 1 */

  /* USER CODE END SVCall_IRQn 1 */
}

/**
  * @brief This function handles Debug monitor.
  */
void DebugMon_Handler(void)
{
  /* USER CODE BEGIN DebugMonitor_IRQn 0 */

  /* USER CODE END DebugMonitor_IRQn 0 */
  /* USER CODE BEGIN DebugMonitor_IRQn 1 */

  /* USER CODE END DebugMonitor_IRQn 1 */
}

/**
  * @brief This function handles Pendable request for system service.
  */
void PendSV_Handler(void)
{
  /* USER CODE BEGIN PendSV_IRQn 0 */

  /* USER CODE END PendSV_IRQn 0 */
  /* USER CODE BEGIN PendSV_IRQn 1 */

  /* USER CODE END PendSV_IRQn 1 */
}

/**
  * @brief This function handles System tick timer.
  */
void SysTick_Handler(void)
{
  /* USER CODE BEGIN SysTick_IRQn 0 */

  /* USER CODE END SysTick_IRQn 0 */

  /* USER CODE BEGIN SysTick_IRQn 1 */

  /* USER CODE END SysTick_IRQn 1 */
}

/******************************************************************************/
/* STM32F1xx Peripheral Interrupt Handlers                                    */
/* Add here the Interrupt Handlers for the used peripherals.                  */
/* For the available peripheral interrupt handler names,                      */
/* please refer to the startup file (startup_stm32f1xx.s).                    */
/******************************************************************************/

/**
  * @brief This function handles DMA1 channel4 global interrupt.
  */
void DMA1_Channel4_IRQHandler(void)
{
  /* USER CODE BEGIN DMA1_Channel4_IRQn 0 */

  /* USER CODE END DMA1_Channel4_IRQn 0 */
  HAL_DMA_IRQHandler(&hdma_usart1_tx);
  /* USER CODE BEGIN DMA1_Channel4_IRQn 1 */

  /* USER CODE END DMA1_Channel4_IRQn 1 */
}

/**
  * @brief This function handles DMA1 channel5 global interrupt.
  */
void DMA1_Channel5_IRQHandler(void)
{
  /* USER CODE BEGIN DMA1_Channel5_IRQn 0 */

  /* USER CODE END DMA1_Channel5_IRQn 0 */
  HAL_DMA_IRQHandler(&hdma_usart1_rx);
  /* USER CODE BEGIN DMA1_Channel5_IRQn 1 */

  /* USER CODE END DMA1_Channel5_IRQn 1 */
}

/**
  * @brief This function handles TIM4 global interrupt.
  */
void TIM4_IRQHandler(void)
{
  /* USER CODE BEGIN TIM4_IRQn 0 */

  /* USER CODE END TIM4_IRQn 0 */
  HAL_TIM_IRQHandler(&htim4);
  /* USER CODE BEGIN TIM4_IRQn 1 */

  /* USER CODE END TIM4_IRQn 1 */
}

/**
  * @brief This function handles USART1 global interrupt.
  */
void USART1_IRQHandler(void)
{
  /* USER CODE BEGIN USART1_IRQn 0 */

  /* USER CODE END USART1_IRQn 0 */
  HAL_UART_IRQHandler(&huart1);
  /* USER CODE BEGIN USART1_IRQn 1 */

  /* USER CODE END USART1_IRQn 1 */
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */
