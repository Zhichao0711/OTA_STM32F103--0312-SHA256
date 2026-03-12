#include "main.h"
#include "fmc.h"
#include "usart.h"



static uint32_t i;
static uint32_t wbuff[1024];
/**
 * @brief STM32F1系列Flash扇区擦除函数
 * @note 用于擦除STM32F1系列单片机内部Flash指定范围的扇区
 * @param start 起始扇区号（以1KB为单位），从0开始计数
 * @param num 要擦除的扇区数量
 * @retval 无
 * @details 该函数执行以下操作：
 *          1. 解锁Flash（调用HAL_FLASH_Unlock()）
 *          2. 循环擦除指定数量的扇区：
 *             - 计算当前扇区的物理地址（0x08000000是STM32F1 Flash起始地址）
 *             - 执行扇区擦除操作（调用FLASH_PageErase()）
 *             - 等待擦除操作完成（检查FLASH_FLAG_BSY标志）
 *             - 清除Flash控制寄存器的页擦除位（PER位）
 *          3. 锁定Flash（调用HAL_FLASH_Lock()）
 * @warning 1. 擦除操作会清除扇区内的所有数据，且不可恢复，请谨慎操作
 *          2. 确保擦除的扇区范围在Flash的有效地址范围内
 *          3. 擦除操作会影响程序的正常运行，建议在系统启动或空闲时执行
 * @see HAL_FLASH_Unlock() - HAL库Flash解锁函数
 * @see FLASH_PageErase() - Flash页擦除函数
 * @see __HAL_FLASH_GET_FLAG() - 获取Flash标志函数
 * @see HAL_FLASH_Lock() - HAL库Flash锁定函数
 */
void ST32F1_EraseFlash(uint16_t start, uint16_t num) {
    uint16_t i;
    HAL_FLASH_Unlock();                     /* 解锁Flash，允许进行擦除操作 */
	 __disable_irq();  
    for(i = 0; i < num; i++) {
        /* 计算当前扇区的物理地址并执行擦除 */
        FLASH_PageErase((0x08000000 + start * 1024) + (1024 * i));
        
        while(__HAL_FLASH_GET_FLAG(FLASH_FLAG_BSY)) {}; /* 等待擦除操作完成 */          
        FLASH->CR &= ~FLASH_CR_PER;         /* 清除页擦除位PER，为下一次擦除做准备 */
    }
	__enable_irq();
    HAL_FLASH_Lock();                       /* 锁定Flash，保护Flash不被意外修改 */        
}

// void ST32F1_EraseFlash(uint16_t start, uint16_t num) 
// {

//    FLASH_EraseInitTypeDef EraseInitStruct;
//    uint32_t PageError = 0;
   
//    // 以下是稳定代码，无需修改
//    HAL_FLASH_Unlock();
   
//    EraseInitStruct.TypeErase = FLASH_TYPEERASE_PAGES;
//    EraseInitStruct.PageAddress = 0x08000000 + start * FLASH_PAGE_SIZE;
//    EraseInitStruct.NbPages = num;
//      __disable_irq();  
//    if(HAL_FLASHEx_Erase(&EraseInitStruct, &PageError) != HAL_OK) {
//        // 错误处理（留给你实现）
// 		printf("error\r\n");
//    }
//    __enable_irq();
//    HAL_FLASH_Lock();
// }
/**
 * @brief STM32F1系列Flash数据写入函数
 * @note 用于向STM32F1系列单片机内部Flash写入32位数据
 * @param saddr Flash写入的起始地址，必须是4字节对齐
 * @param wdata 指向要写入数据的32位指针
 * @param wnum 要写入的字节数，必须是4的倍数
 * @retval 无
 * @details 该函数执行以下操作：
 *          1. 解锁Flash（调用HAL_FLASH_Unlock()）
 *          2. 循环写入数据，每次写入32位（4字节）：
 *             - 调用HAL_FLASH_Program()写入一个32位数据
 *             - 递减剩余字节数（每次减4）
 *             - 更新写入地址（每次加4）
 *             - 更新数据指针（每次加1，因为是32位指针）
 *          3. 锁定Flash（调用HAL_FLASH_Lock()）
 * @warning 1. 写入前必须确保目标地址已经擦除（Flash只能从1写0，擦除后全为1）
 *          2. 写入地址必须是4字节对齐的
 *          3. 写入的字节数必须是4的倍数
 *          4. 确保写入的地址范围在Flash的有效地址范围内
 *          5. Flash写入次数有限制（通常为10000次），避免频繁写入
 * @see HAL_FLASH_Unlock() - HAL库Flash解锁函数
 * @see HAL_FLASH_Program() - Flash编程函数
 * @see HAL_FLASH_Lock() - HAL库Flash锁定函数
 * @see ST32F1_EraseFlash() - Flash扇区擦除函数
 */
void ST32F1_WriteFlash(uint32_t saddr, uint32_t *wdata, uint16_t wnum)
{
    HAL_FLASH_Unlock();                  /* 1. 解锁Flash，允许进行写入操作 */
    while(wnum) {                        /* 2. 循环写入数据，直到所有字节都写入完成 */
        /* HAL库函数会自动处理等待和错误检查 */
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, saddr, *wdata);  /* 写入一个32位数据 */
        wnum -= 4;                       /* 减少剩余字节数（每次写入4字节） */
        saddr += 4;                      /* 移动到下一个32位地址 */
        wdata++;                         /* 移动数据指针到下一个32位数据 */
    }   
    HAL_FLASH_Lock();                    /* 3. 锁定Flash，保护Flash不被意外修改 */  
}

void Flash_EAW_Test(void){
	for(i = 0;i< 1024;i++){
		wbuff[i] = 0x87654321;
	}
	ST32F1_EraseFlash(60,4);
	ST32F1_WriteFlash(60*1024+0x08000000, wbuff,4*1024);
		for(i = 0;i< 1024;i++){
			printf("%x\r\n",*(uint32_t *)(60*1024+0x08000000+(i*4)));
		}
	ST32F1_EraseFlash(60,4);
		for(i = 0;i< 1024;i++){
			printf("%x\r\n",*(uint32_t *)(60*1024+0x08000000+(i*4)));
		}
}

