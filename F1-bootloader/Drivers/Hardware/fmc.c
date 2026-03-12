#include "fmc.h"

#include "stm32f1xx_hal.h"

/*
 * 功能: 擦除指定范围的内部 Flash 页。
 * 参数: start - 起始页号。
 *       num - 页数量或循环次数。
 * 返回: 无。
 * 说明: 函数会解锁 Flash，并在擦除期间暂时关闭中断。
 */
void ST32F1_EraseFlash(uint16_t start, uint16_t num)
{
    FLASH_EraseInitTypeDef erase_init;
    uint32_t page_error;

    if (num == 0U)
    {
        return;
    }

    /* 按 STM32F1 每页 1 KiB 的布局换算实际擦除首地址。 */
    erase_init.TypeErase = FLASH_TYPEERASE_PAGES;
    erase_init.PageAddress = FLASH_BASE + (uint32_t)start * 1024UL;
    erase_init.NbPages = num;
    page_error = 0U;

    /* 擦除期间关闭中断，避免执行流落在正在擦写的 Flash 区域。 */
    HAL_FLASH_Unlock();
    __disable_irq();
    (void)HAL_FLASHEx_Erase(&erase_init, &page_error);
    __enable_irq();
    HAL_FLASH_Lock();
}

/*
 * 功能: 按 32 位字对齐方式把数据写入内部 Flash。
 * 参数: saddr - 内部 Flash 写入起始地址。
 *       wdata - 待写入的数据或写入缓冲区。
 *       wnum - 写入字节数，需按 4 字节对齐。
 * 返回: 无。
 * 说明: 调用前应先完成目标区域擦除，写入长度必须是 4 字节对齐。
 */
void ST32F1_WriteFlash(uint32_t saddr, const uint32_t *wdata, uint16_t wnum)
{
    uint16_t offset;

    if ((wdata == NULL) || (wnum == 0U) || ((wnum & 0x03U) != 0U))
    {
        return;
    }

    /* STM32F1 以 32 位字为单位编程，因此按 4 字节步进写入。 */
    HAL_FLASH_Unlock();

    for (offset = 0U; offset < wnum; offset += 4U)
    {
        /* 每次写入一个字，并根据偏移换算目标地址。 */
        (void)HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD,
                                saddr + offset,
                                wdata[offset / 4U]);
    }

    HAL_FLASH_Lock();
}
