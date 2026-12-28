/**
 * @file chip.c
 * @ingroup embr_lite_stm32g4
 * @brief The STM32G4's reset causes, unique ID, CRC unit, watchdog, option
 *        bytes, vector table, reset and jump, on the registers.
 */

/* ==== Application Includes ================================================ */
#include <embr/lite/stm32g4/chip.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Private Macros ====================================================== */

/** @brief IWDG keys. */
#define CHIP_IWDG_KEY_START  0xCCCCU
#define CHIP_IWDG_KEY_ACCESS 0x5555U
#define CHIP_IWDG_KEY_RELOAD 0xAAAAU

/** @brief Vector table entries copied to RAM (16 core + 102 IRQs, 512 B aligned). */
#define CHIP_VECTOR_COUNT 128U

/** @brief Last bootloader page (pages 0..23 = 48 KB). */
#define CHIP_BOOT_WRP_LAST_PAGE 23U

/** @brief Minimum BOR level considered power-safe on G4 (level 3 ~= 2.5 V). */
#define CHIP_MIN_SAFE_BOR_LEV 3U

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
    RCC->APB1ENR1 |= RCC_APB1ENR1_PWREN | RCC_APB1ENR1_RTCAPBEN;
    (void)RCC->APB1ENR1;
    PWR->CR1 |= PWR_CR1_DBP;
    (void)PWR->CR1;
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
    if ((csr & RCC_CSR_BORRSTF) != 0U)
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
        cause |= EMBR_LITE_RESET_PIN;
    }
    RCC->APB1ENR1 |= RCC_APB1ENR1_PWREN;
    (void)RCC->APB1ENR1;
    const uint32_t power = PWR->SR1;
    PWR->SCR             = PWR_SCR_CSBF;
    if (((power & PWR_SR1_SBF) != 0U) &&
        ((power & (PWR_SR1_WUF | PWR_SR1_WUFI)) != 0U) &&
        ((cause & (EMBR_LITE_RESET_SOFTWARE | EMBR_LITE_RESET_WATCHDOG)) == 0U))
    {
        /* Waking counts as a power reset, but isn't one. The program finds the
         * wake-up flags, and those alone, still set. */
        cause = EMBR_LITE_RESET_WAKE;
    }
    else
    {
        PWR->SCR =
            PWR_SCR_CWUF; /* They outlive every reset but that of power */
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
    return TAMP->BKP31R;
}

void
embrLiteChipKeepWord
(
    uint32_t word
)
{
    chipOpenBackup();
    TAMP->BKP31R = word;
}

void
embrLiteChipUid
(
    uint8_t uid[12]
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    (void)memcpy(uid, (const void *)UID_BASE, 12U);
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
    CRC->CR = CRC_CR_RESET;
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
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
    IWDG->KR = CHIP_IWDG_KEY_RELOAD;
}

uint32_t
embrLiteChipOptionBytes
(
    void
)
{
    const uint32_t optr   = FLASH->OPTR;
    const uint32_t wrp1ar = FLASH->WRP1AR;
    const uint32_t wrpStart =
        (wrp1ar & FLASH_WRP1AR_WRP1A_STRT_Msk) >> FLASH_WRP1AR_WRP1A_STRT_Pos;
    const uint32_t wrpEnd =
        (wrp1ar & FLASH_WRP1AR_WRP1A_END_Msk) >> FLASH_WRP1AR_WRP1A_END_Pos;
    const bool bWrpActive = (wrpStart <= wrpEnd) && (wrpStart == 0U) &&
                            (wrpEnd >= CHIP_BOOT_WRP_LAST_PAGE);

    const uint32_t borLev =
        (optr & FLASH_OPTR_BOR_LEV_Msk) >> FLASH_OPTR_BOR_LEV_Pos;
    const bool     bBorSafe = borLev >= CHIP_MIN_SAFE_BOR_LEV;
    const uint32_t rdp      = (optr & FLASH_OPTR_RDP_Msk) >> FLASH_OPTR_RDP_Pos;

    uint32_t report = (rdp << EMBR_LITE_OPT_RDP_SHIFT);
    if (bWrpActive)
    {
        report |= EMBR_LITE_OPT_PORTABLE_PROT | EMBR_LITE_OPT_WRP_MASK;
    }
    if (bBorSafe)
    {
        report |= EMBR_LITE_OPT_PORTABLE_BOR;
    }
    else
    {
        report |= (EMBR_LITE_OPT_BOR_MASK << EMBR_LITE_OPT_BOR_SHIFT);
    }
    return report;
}

void
embrLiteChipVectorsToRam
(
    uint32_t flashBase
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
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
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    ((void (*)(void))entry)();
    for (;;)
    {
    }
}
