/**
 * @file flash.c
 * @ingroup embr_lite_stm32g4
 * @brief Register-level 64-bit double-word programming and dual-bank 2 KB page
 *        erase (RM0440 §3.3), limited to the slot of the board's layout.
 */

/* ==== Application Includes ================================================ */
#include <embr/lite/stm32g4/flash.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx.h>

/* ==== Private Macros ====================================================== */

#define FLASH_KEY1 0x45670123UL
#define FLASH_KEY2 0xCDEF89ABUL
#define FLASH_ERRORS                                                           \
    (FLASH_SR_OPERR | FLASH_SR_PROGERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR |   \
     FLASH_SR_SIZERR | FLASH_SR_PGSERR | FLASH_SR_MISERR | FLASH_SR_FASTERR |  \
     FLASH_SR_RDERR | FLASH_SR_OPTVERR)
#define FLASH_BANK1_PAGES 128U

/* ==== Private Function Implementations ==================================== */

static void
flashUnlock
(
    void
)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0U)
    {
        FLASH->KEYR = FLASH_KEY1;
        FLASH->KEYR = FLASH_KEY2;
        __ISB();
    }
}

static void
flashWaitIdle
(
    void
)
{
    while ((FLASH->SR & FLASH_SR_BSY) != 0U)
    {
    }
}

/** @brief Drops stale lines from the ART caches after an erase or program. */
static void
flashFlushCaches
(
    void
)
{
    const uint32_t acr = FLASH->ACR;
    FLASH->ACR         = acr & ~(FLASH_ACR_DCEN | FLASH_ACR_ICEN);
    FLASH->ACR = (acr & ~(FLASH_ACR_DCEN | FLASH_ACR_ICEN)) | FLASH_ACR_DCRST |
                 FLASH_ACR_ICRST;
    FLASH->ACR = acr & ~(FLASH_ACR_DCRST | FLASH_ACR_ICRST);
}

/** @brief Locks the controller and reports the last operation's errors. */
static bool
flashFinish
(
    void
)
{
    const uint32_t sr = FLASH->SR;
    FLASH->CR         = FLASH_CR_LOCK;
    FLASH->SR         = FLASH_SR_EOP | FLASH_ERRORS;
    flashFlushCaches();
    return (sr & FLASH_ERRORS) == 0U;
}

/* ==== Public Function Implementations ===================================== */

bool
embrLiteFlashProgramDoubleWord
(
    uint32_t address,
    uint64_t value
)
{
    if ((address & 7U) != 0U)
    {
        return false;
    }
    flashWaitIdle();
    flashUnlock();
    FLASH->SR = FLASH_SR_EOP | FLASH_ERRORS;
    FLASH->CR = FLASH_CR_PG;
    /* NOLINTBEGIN(performance-no-int-to-ptr) */
    *(volatile uint32_t *)address        = (uint32_t)(value & 0xFFFFFFFFULL);
    *(volatile uint32_t *)(address + 4U) = (uint32_t)(value >> 32U);
    /* NOLINTEND(performance-no-int-to-ptr) */
    __DSB();
    flashWaitIdle();
    return flashFinish();
}

void
embrLiteFlashEraseStart
(
    uint32_t pageNumber
)
{
    flashWaitIdle();
    flashUnlock();
    FLASH->SR   = FLASH_SR_EOP | FLASH_ERRORS;
    uint32_t cr = FLASH_CR_PER | ((pageNumber & 0x7FU) << FLASH_CR_PNB_Pos);
    if (pageNumber >= FLASH_BANK1_PAGES)
    {
        cr |= FLASH_CR_BKER;
    }
    FLASH->CR = cr;
    FLASH->CR = cr | FLASH_CR_STRT;
}

embrLiteEraseState_t
embrLiteFlashErasePoll
(
    void
)
{
    if ((FLASH->SR & FLASH_SR_BSY) != 0U)
    {
        return EMBR_LITE_ERASE_BUSY;
    }
    return flashFinish() ? EMBR_LITE_ERASE_DONE : EMBR_LITE_ERASE_ERROR;
}
