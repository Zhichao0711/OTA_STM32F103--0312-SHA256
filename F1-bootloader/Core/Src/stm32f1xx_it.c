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

__asm void HardFault_Handler(void)
{
    IMPORT HardFault_C_Handler  // 声明C函数名
    TST    lr, #4               // 检查LR.bit2
    ITE    EQ
    MRSEQ  r0, MSP              // EQ: 用MSP
    MRSNE  r0, PSP              // NE: 用PSP
    B      HardFault_C_Handler  // 跳转到C函数，R0作为参数
}
// C函数：必须与原函数名不一致，且接受R0传递的指针
void HardFault_C_Handler(uint32_t *hardfault_args)
{
   // 1. 正确读取栈帧（Cortex-M自动压栈顺序）
    uint32_t stacked_r0   = hardfault_args[0];
    uint32_t stacked_r1   = hardfault_args[1];
    uint32_t stacked_r2   = hardfault_args[2];
    uint32_t stacked_r3   = hardfault_args[3];
    uint32_t stacked_r12  = hardfault_args[4];
    uint32_t stacked_lr   = hardfault_args[5];
    uint32_t stacked_pc   = hardfault_args[6];  // 关键：出错指令地址
    uint32_t stacked_psr  = hardfault_args[7];

    // 2. 保存到全局变量（供调试器查看，作为printf崩溃的备份）
    static struct {
        uint32_t r0, r1, r2, r3, r12, lr, pc, psr;
        uint32_t cfsr, hfsr, mmfar, bfar, afsr;
        uint8_t printf_ok;  // 标记printf是否成功
    } fault_info = {0};

    fault_info.r0  = stacked_r0;
    fault_info.r1  = stacked_r1;
    fault_info.r2  = stacked_r2;
    fault_info.r3  = stacked_r3;
    fault_info.r12 = stacked_r12;
    fault_info.lr  = stacked_lr;
    fault_info.pc  = stacked_pc;
    fault_info.psr = stacked_psr;
    
    // 3. 读取核心Fault状态寄存器（查找根本原因）
    fault_info.cfsr  = SCB->CFSR;   // 0xE000ED28
    fault_info.hfsr  = SCB->HFSR;   // 0xE000ED2C
    fault_info.mmfar = SCB->MMFAR;  // 0xE000ED34
    fault_info.bfar  = SCB->BFAR;   // 0xE000ED38

    // 4. 【危险操作】尝试printf（可能触发二次Fault）
    //    如果printf崩溃，fault_info数据已保存，调试器可查
    fault_info.printf_ok = 0;  // 标记未成功
    
    // 使用snprintf格式化到缓冲区，减少printf工作量
    char buffer[256];
    snprintf(buffer, sizeof(buffer),
        "\r\n"
        "========== HARD FAULT ==========\r\n"
        "PC  = 0x%08lX (故障指令地址)\r\n"
        "LR  = 0x%08lX (返回地址)\r\n"
        "CFSR= 0x%08lX (可配置Fault状态)\r\n"
        "HFSR= 0x%08lX (HardFault状态)\r\n"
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
    
    // 尝试输出（如果UART还能工作）
    printf("%s", buffer);
    fault_info.printf_ok = 1;  // 标记成功

    // 5. 自动解析故障原因（打印到串口）
    uart_print_fault_reason(fault_info.cfsr, fault_info.hfsr);
    
    // 6. 安全停止：触发调试断点 + 死循环
    __asm volatile("BKPT #0");
    while(1) {
        // 可选：LED闪烁提示（如果printf失败，至少有个灯）
        // HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
        // HAL_Delay(500);  // 注意：HAL_Delay可能依赖Systick，在HardFault中可能不准
    }
}
// 辅助函数：解析并打印故障原因（不依赖printf）
void uart_print_fault_reason(uint32_t cfsr, uint32_t hfsr)
{
    printf("---- 故障原因分析 ----\r\n");
    
    // 解析CFSR（Configuable Fault Status Register）
    if(cfsr & (1 << 0))  printf("  [X] IACCVIOL: 指令访问冲突（非法PC跳转）\r\n");
    if(cfsr & (1 << 1))  printf("  [X] DACCVIOL: 数据访问冲突（非法内存读写）\r\n");
    if(cfsr & (1 << 3))  printf("  [X] MUNSTKERR: 异常返回时堆栈错误\r\n");
    if(cfsr & (1 << 7))  printf("  [X] STKERR: 异常压栈错误 -> 栈溢出!\r\n");
    if(cfsr & (1 << 8))  printf("  [X] UNSTKERR: 异常出栈错误\r\n");
    if(cfsr & (1 << 9))  printf("  [X] PRECISERR: 精确总线错误（地址在BFAR中）\r\n");
    if(cfsr & (1 << 10)) printf("  [X] IMPRECISERR: 非精确总线错误（写缓冲导致）\r\n");
    if(cfsr & (1 << 11)) printf("  [X] BFARVALID: 总线错误地址有效（见BFAR）\r\n");
    
    // 解析HFSR（HardFault Status Register）
    if(hfsr & (1 << 30)) printf("  [X] FORCED: 其他Fault被强制升级为HardFault\r\n");
    if(hfsr & (1 << 31)) printf("  [X] DEBUGEVT: 调试事件（忽略）\r\n");
    
    printf("请用Keil反汇编PC地址，定位故障代码\r\n");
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
