/**
 * @file platform.c
 * @ingroup embr_boot_port_rp2350
 * @brief RP2350 chip, clock, CRC-32/MPEG-2, unique ID, watchdog, button, and
 *        ARM/RISC-V app handoff primitives.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/port/rp2350/platform.h>

/* ==== System Includes ===================================================== */
#include <hardware/clocks.h>
#include <hardware/flash.h>
#include <hardware/gpio.h>
#include <hardware/regs/powman.h>
#include <hardware/regs/watchdog.h>
#include <hardware/structs/powman.h>
#include <hardware/structs/watchdog.h>
#include <hardware/sync.h>
#include <hardware/timer.h>
#include <hardware/watchdog.h>
#if !defined(__riscv)
#include <hardware/structs/nvic.h>
#include <hardware/structs/scb.h>
#include <hardware/structs/systick.h>
#endif
#include <pico/platform.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Private Macros ====================================================== */

/** @brief The last of POWMAN's scratch registers, for embrLiteChipKeepWord(). */
#define RP2350_KEPT_SCRATCH 7U

#define RP2350_RESET_SCRATCH_TAG_MASK 0xFFFF0000UL
#define RP2350_RESET_SCRATCH_TAG_VAL  0xE3B70000UL
/* The watchdog timeout for the app's feeds, and its complement (scratch[0]
 * is the reset tag; pico-sdk owns scratch[4..7]). */
#define RP2350_WDG_TIMEOUT_SCRATCH       1U
#define RP2350_WDG_TIMEOUT_CHECK_SCRATCH 2U

/* ==== Private Variables =================================================== */

static uint8_t s_uid8[8];
static bool    s_bUidCached = false;

/* ==== Public Function Implementations ===================================== */

void
embrLiteChipWatchdogStart
(
    uint32_t timeoutMs
)
{
    /* pico-sdk's watchdog_update() reloads a value only watchdog_enable()
     * sets, in the image that called it: hand the timeout to the app
     * (src/boot/app/rp2350/app_port.c reads it back to arm its own feeds). */
    watchdog_hw->scratch[RP2350_WDG_TIMEOUT_SCRATCH]       = timeoutMs;
    watchdog_hw->scratch[RP2350_WDG_TIMEOUT_CHECK_SCRATCH] = ~timeoutMs;
    watchdog_enable(timeoutMs, true);
}

void
embrLiteChipWatchdogKick
(
    void
)
{
    watchdog_update();
}

void
embrLiteChipVectorsToRam
(
    uint32_t flashBase
)
{
    (void)flashBase;
}

uint32_t
embrLiteChipTakeResetCause
(
    void
)
{
    uint32_t cause = 0U;

    const uint32_t scratch = watchdog_hw->scratch[0];
    if ((scratch & RP2350_RESET_SCRATCH_TAG_MASK) ==
        RP2350_RESET_SCRATCH_TAG_VAL)
    {
        cause                   |= scratch & 0xFFFFU;
        watchdog_hw->scratch[0]  = 0U;
    }

    const uint32_t wdReason = watchdog_hw->reason;
    if ((wdReason & WATCHDOG_REASON_TIMER_BITS) != 0U)
    {
        cause |= EMBR_LITE_RESET_WATCHDOG;
    }
    if ((wdReason & WATCHDOG_REASON_FORCE_BITS) != 0U)
    {
        cause |= EMBR_LITE_RESET_SOFTWARE;
    }

    const uint32_t chipReset = powman_hw->chip_reset;
    if ((chipReset & (POWMAN_CHIP_RESET_HAD_POR_BITS |
                      POWMAN_CHIP_RESET_HAD_BOR_BITS)) != 0U)
    {
        cause |= EMBR_LITE_RESET_POWER;
    }
    if ((chipReset & (POWMAN_CHIP_RESET_HAD_RUN_LOW_BITS |
                      POWMAN_CHIP_RESET_HAD_DP_RESET_REQ_BITS |
                      POWMAN_CHIP_RESET_HAD_RESCUE_BITS)) != 0U)
    {
        cause |= EMBR_LITE_RESET_PIN;
    }
    if ((chipReset & (POWMAN_CHIP_RESET_HAD_WATCHDOG_RESET_SWCORE_BITS |
                      POWMAN_CHIP_RESET_HAD_WATCHDOG_RESET_POWMAN_BITS |
                      POWMAN_CHIP_RESET_HAD_WATCHDOG_RESET_RSM_BITS)) != 0U)
    {
        cause |= EMBR_LITE_RESET_WATCHDOG;
    }
    if ((chipReset & POWMAN_CHIP_RESET_HAD_HZD_SYS_RESET_REQ_BITS) != 0U)
    {
        cause |= EMBR_LITE_RESET_SOFTWARE;
    }

    if ((cause == 0U) &&
        ((chipReset & POWMAN_CHIP_RESET_HAD_SWCORE_PD_BITS) != 0U))
    {
        cause = EMBR_LITE_RESET_WAKE;
    }
    if (cause == 0U)
    {
        cause = EMBR_LITE_RESET_POWER;
    }
    return cause;
}

uint32_t
embrLiteChipKeptWord
(
    void
)
{
    return powman_hw->scratch[RP2350_KEPT_SCRATCH];
}

void
embrLiteChipKeepWord
(
    uint32_t word
)
{
    powman_hw->scratch[RP2350_KEPT_SCRATCH] = word;
}

void
embrLiteChipUid
(
    uint8_t uidOut[12]
)
{
    if (uidOut == NULL)
    {
        return;
    }
    if (!s_bUidCached)
    {
        flash_get_unique_id(s_uid8);
        s_bUidCached = true;
    }
    (void)memcpy(uidOut, s_uid8, 8U);
    for (uint32_t i = 0U; i < 4U; ++i)
    {
        uidOut[8U + i] = s_uid8[i] ^ s_uid8[4U + i];
    }
}

uint32_t
embrLiteChipCrc
(
    uint32_t address,
    uint32_t len
)
{
    /* CRC-32/MPEG-2 over 32-bit little-endian words (matching
     * embrBootImageCrc32Update() and STM32 hardware CRC word order). */
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    const volatile uint8_t *pBytes = (const volatile uint8_t *)address;
    uint32_t                crc    = 0xFFFFFFFFUL;
    for (uint32_t i = 0U; (i + 4U) <= len; i += 4U)
    {
        const uint32_t word  = (uint32_t)pBytes[i] |
                               ((uint32_t)pBytes[i + 1U] << 8U) |
                               ((uint32_t)pBytes[i + 2U] << 16U) |
                               ((uint32_t)pBytes[i + 3U] << 24U);
        crc                 ^= word;
        for (uint32_t bit = 0U; bit < 32U; ++bit)
        {
            if ((crc & 0x80000000UL) != 0UL)
            {
                crc = (crc << 1U) ^ 0x04C11DB7UL;
            }
            else
            {
                crc <<= 1U;
            }
        }
    }
    return crc;
}

uint32_t
embrLiteChipOptionBytes
(
    void
)
{
    return EMBR_LITE_OPT_PORTABLE_PROT | EMBR_LITE_OPT_PORTABLE_BOR;
}

_Noreturn void
embrLiteChipJump
(
    uint32_t appBase,
    uint32_t sp,
    uint32_t entry
)
{
    (void)save_and_disable_interrupts();
#if defined(__riscv)
    (void)sp;
    uint32_t targetEntry = entry;
    /* Scan the app's PICOBIN IMAGE_DEF block (first 512 bytes) for an
     * ENTRY_POINT item so RISC-V flash builds jump to _reset_handler rather
     * than executing .binary_info_header data at appBase. */
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    const volatile uint32_t *pWords = (const volatile uint32_t *)appBase;
    for (uint32_t idx = 0U; idx < 120U; ++idx)
    {
        if (pWords[idx] == 0xFFFFDED3UL)
        {
            uint32_t pos = idx + 1U;
            while ((pos + 1U) < 128U)
            {
                const uint32_t hdr      = pWords[pos];
                const uint32_t itemType = hdr & 0xFFU;
                const uint32_t words    = (hdr >> 8U) & 0xFFU;
                if ((itemType == 0xFFU) || (words == 0U) ||
                    ((pos + words) >= 128U))
                {
                    break;
                }
                if ((itemType == 0x44U) && (words >= 2U))
                {
                    const uint32_t cand = pWords[pos + 1U];
                    if ((cand >= appBase) && (cand < 0x10400000UL))
                    {
                        targetEntry = cand;
                    }
                    break;
                }
                pos += words;
            }
            break;
        }
    }
    __asm volatile("csrw mie, zero");
    __asm volatile("jr %0" : : "r"(targetEntry));
#else
    systick_hw->csr  = 0U;
    nvic_hw->icer[0] = 0xFFFFFFFFUL;
    nvic_hw->icer[1] = 0xFFFFFFFFUL;
    nvic_hw->icpr[0] = 0xFFFFFFFFUL;
    nvic_hw->icpr[1] = 0xFFFFFFFFUL;
    scb_hw->vtor     = appBase;
    __dsb();
    __isb();
    __asm volatile("msr msp, %0\n"
                   "cpsie i\n"
                   "bx %1\n"
                   :
                   : "r"(sp), "r"(entry)
                   : "memory");
#endif
    for (;;)
    {
    }
}

_Noreturn void
embrLiteChipReset
(
    void
)
{
    watchdog_reboot(0U, 0U, 0U);
    for (;;)
    {
        tight_loop_contents();
    }
}

void
embrLiteClockStartAtReset
(
    void
)
{
}

bool
embrLiteClockInit
(
    const embrLiteClock_t *pClock
)
{
    const uint32_t targetHz = (pClock != NULL && pClock->sysclkHz != 0U)
                                  ? pClock->sysclkHz
                                  : 150000000UL;
    if (clock_get_hz(clk_sys) == targetHz)
    {
        return true;
    }
    return set_sys_clock_hz(targetHz, false);
}

uint32_t
embrLiteClockNowMs
(
    void
)
{
    return (uint32_t)(time_us_64() / 1000ULL);
}

void
embrLiteClockDelayMs
(
    uint32_t ms
)
{
    busy_wait_ms(ms);
}

void
embrLiteButtonInit
(
    const embrLiteButton_t *pBtn
)
{
    if (pBtn == NULL)
    {
        return;
    }
    gpio_init(pBtn->pin.gpio);
    gpio_set_dir(pBtn->pin.gpio, GPIO_IN);
    gpio_set_pulls(pBtn->pin.gpio, pBtn->bActiveLow, !pBtn->bActiveLow);
}

void
embrLiteButtonRelease
(
    const embrLiteButton_t *pBtn
)
{
    if (pBtn == NULL)
    {
        return;
    }
    gpio_set_pulls(pBtn->pin.gpio, false, false);
    gpio_deinit(pBtn->pin.gpio);
}

bool
embrLiteButtonDown
(
    const embrLiteButton_t *pBtn
)
{
    if (pBtn == NULL)
    {
        return false;
    }
    const bool level = gpio_get(pBtn->pin.gpio);
    return pBtn->bActiveLow ? !level : level;
}
