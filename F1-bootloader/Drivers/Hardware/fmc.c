#include "fmc.h"

#include "stm32f1xx_hal.h"

/* Erase a contiguous region of 1 KiB internal flash pages. */
void ST32F1_EraseFlash(uint16_t start, uint16_t num)
{
    FLASH_EraseInitTypeDef erase_init;
    uint32_t page_error;

    if (num == 0U)
    {
        return;
    }

    erase_init.TypeErase = FLASH_TYPEERASE_PAGES;
    erase_init.PageAddress = FLASH_BASE + (uint32_t)start * 1024UL;
    erase_init.NbPages = num;
    page_error = 0U;

    HAL_FLASH_Unlock();
    __disable_irq();
    (void)HAL_FLASHEx_Erase(&erase_init, &page_error);
    __enable_irq();
    HAL_FLASH_Lock();
}

/* Program aligned words into internal flash after the caller has erased it. */
void ST32F1_WriteFlash(uint32_t saddr, const uint32_t *wdata, uint16_t wnum)
{
    uint16_t offset;

    if ((wdata == NULL) || (wnum == 0U) || ((wnum & 0x03U) != 0U))
    {
        return;
    }

    HAL_FLASH_Unlock();

    for (offset = 0U; offset < wnum; offset += 4U)
    {
        (void)HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD,
                                saddr + offset,
                                wdata[offset / 4U]);
    }

    HAL_FLASH_Lock();
}
