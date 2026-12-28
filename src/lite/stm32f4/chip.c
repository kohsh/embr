/**
 * @file chip.c
 * @ingroup embr_lite_stm32f4
 * @brief The STM32F4's reset causes, unique ID, CRC unit, watchdog, option
 *        bytes, vector table, reset and jump, on the registers.
 */

/* ==== Application Includes ================================================ */
#include <embr/lite/stm32f4/chip.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Private Macros ====================================================== */

/** @brief The unique device ID (RM0383 §28.2). */
#define CHIP_UID_ADDRESS 0x1FFF7A10UL

/** @brief IWDG keys. */
#define CHIP_IWDG_KEY_START  0xCCCCU
#define CHIP_IWDG_KEY_ACCESS 0x5555U
#define CHIP_IWDG_KEY_RELOAD 0xAAAAU

/** @brief Vector table entries copied to RAM: enough for any STM32F4 (16
 *         core + up to 98 IRQs), and 512 bytes, VTOR's alignment. */
#define CHIP_VECTOR_COUNT 128U

/* ==== Private Variables =================================================== */

/** @brief The vector table in RAM. */
__attribute__((aligned(512))) static uint32_t s_ramVectors[CHIP_VECTOR_COUNT];

/* ==== Private Function Implementations ==================================== */

/** @brief Lets the backup registers be written. */
static void
chipOpenBackup
(
    void
)
{
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR |= PWR_CR_DBP;
    (void)PWR->CR;
}

/* ==== Public Function Implementations ===================================== */

uint32_t
embrLiteChipTakeResetCause
(
    void
)
{
    const uint32_t csr   = RCC->CSR;
    uint32_t       cause = 0U;
    if ((csr & (RCC_CSR_PORRSTF | RCC_CSR_BORRSTF)) != 0U)
    {
        cause |= EMBR_LITE_RESET_POWER;
    }
    if ((csr & RCC_CSR_SFTRSTF) != 0U)
    {
        cause |= EMBR_LITE_RESET_SOFTWARE;
    }
    if ((csr & (RCC_CSR_IWDGRSTF | RCC_CSR_WWDGRSTF)) != 0U)
    {
        cause |= EMBR_LITE_RESET_WATCHDOG;
    }
    if (((csr & RCC_CSR_PINRSTF) != 0U) && (cause == 0U))
    {
        /* Every reset also pulls NRST, so PIN alone means the pin. */
        cause |= EMBR_LITE_RESET_PIN;
    }
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    const uint32_t power  = PWR->CSR;
    PWR->CR              |= PWR_CR_CSBF;
    if (((power & (PWR_CSR_SBF | PWR_CSR_WUF)) ==
         (PWR_CSR_SBF | PWR_CSR_WUF)) &&
        ((cause & (EMBR_LITE_RESET_SOFTWARE | EMBR_LITE_RESET_WATCHDOG)) == 0U))
    {
        /* Waking counts as a power reset, but isn't one. The program finds the
         * wake-up flag, and that alone, still set. */
        cause = EMBR_LITE_RESET_WAKE;
    }
    else
    {
        PWR->CR |= PWR_CR_CWUF;
    }
    RCC->CSR |= RCC_CSR_RMVF;
    return cause;
}

uint32_t
embrLiteChipKeptWord
(
    void
)
{
    chipOpenBackup();
    return RTC->BKP19R;
}

void
embrLiteChipKeepWord
(
    uint32_t word
)
{
    chipOpenBackup();
    RTC->BKP19R = word;
}

void
embrLiteChipUid
(
    uint8_t uid[12]
)
{
    (void)memcpy(uid, (const void *)CHIP_UID_ADDRESS, 12U);
}

uint32_t
embrLiteChipCrc
(
    uint32_t address,
    uint32_t len
)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_CRCEN;
    (void)RCC->AHB1ENR;
    CRC->CR                        = CRC_CR_RESET;
    const volatile uint32_t *pWord = (const volatile uint32_t *)address;
    for (uint32_t i = 0U; i < (len / 4U); ++i)
    {
        CRC->DR = pWord[i];
        if ((i & 0x3FFFU) == 0U)
        {
            embrLiteChipWatchdogKick();
        }
    }
    const uint32_t crc  = CRC->DR;
    RCC->AHB1ENR       &= ~RCC_AHB1ENR_CRCEN;
    return crc;
}

static void
iwdgWaitIdle
(
    void
)
{
    for (uint32_t i = 0U;
         (i < 100000UL) && ((IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0U);
         ++i)
    {
    }
}

void
embrLiteChipWatchdogStart
(
    uint32_t timeoutMs
)
{
    /* LSI about 32 kHz, prescaler 64: 0.5 kHz, so reload = ms / 2. */
    uint32_t reload = timeoutMs / 2U;
    if (reload > 0xFFFU)
    {
        reload = 0xFFFU;
    }
    IWDG->KR = CHIP_IWDG_KEY_START;
    IWDG->KR = CHIP_IWDG_KEY_ACCESS;
    iwdgWaitIdle();
    IWDG->PR  = 4U; /* /64 */
    IWDG->RLR = reload;
    iwdgWaitIdle();
    IWDG->KR = CHIP_IWDG_KEY_RELOAD;
}

void
embrLiteChipWatchdogKick
(
    void
)
{
    /* Harmless while the watchdog is stopped; an app inherits it running. */
    IWDG->KR = CHIP_IWDG_KEY_RELOAD;
}

uint32_t
embrLiteChipOptionBytes
(
    void
)
{
    const uint32_t optcr = FLASH->OPTCR;
    const uint32_t wrp =
        (~(optcr >> FLASH_OPTCR_nWRP_Pos)) & EMBR_LITE_OPT_WRP_MASK;
    const uint32_t bor =
        (optcr >> FLASH_OPTCR_BOR_LEV_Pos) & EMBR_LITE_OPT_BOR_MASK;
    const uint32_t rdp = (optcr >> FLASH_OPTCR_RDP_Pos) & 0xFFU;
    return wrp | (bor << EMBR_LITE_OPT_BOR_SHIFT) |
           (rdp << EMBR_LITE_OPT_RDP_SHIFT);
}

void
embrLiteChipVectorsToRam
(
    uint32_t flashBase
)
{
    (void)memcpy(s_ramVectors, (const void *)flashBase, sizeof(s_ramVectors));
    SCB->VTOR = (uint32_t)s_ramVectors;
    __DSB();
    __ISB();
}

_Noreturn void
embrLiteChipReset
(
    void
)
{
    NVIC_SystemReset();
}

_Noreturn void
embrLiteChipJump
(
    uint32_t vectorTable,
    uint32_t sp,
    uint32_t entry
)
{
    __disable_irq();
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;
    for (uint32_t i = 0U; i < 8U; ++i)
    {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }
    SCB->VTOR = vectorTable;
    __DSB();
    __ISB();
    __set_MSP(sp);
    __enable_irq();
    ((void (*)(void))entry)();
    for (;;)
    {
    }
}
