/**
 * @file platform.c
 * @ingroup embr_boot_port_espidf
 * @brief Chip, clock, and button primitives on ESP-IDF, for its 2nd-stage
 *        bootloader (`BOOTLOADER_BUILD`) and for apps.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/espidf/handoff.h>
#include <embr/boot/port/espidf/platform.h>

/* ==== System Includes ===================================================== */
#include <bootloader_common.h>
#include <bootloader_flash_priv.h>
#include <esp_cpu.h>
#include <esp_rom_gpio.h>
#include <esp_rom_sys.h>
#include <hal/gpio_ll.h>
#include <hal/wdt_hal.h>
#include <rom/rtc.h>
#include <sdkconfig.h>
#include <soc/gpio_struct.h>
#include <soc/rtc.h>
#if !defined(BOOTLOADER_BUILD)
#include <esp_mac.h>
#include <esp_system.h>
#include <esp_timer.h>
#endif

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Compile-Time Checks ================================================= */

#if !defined(CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC)
#error "Embr Boot on ESP-IDF needs CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC=y"
#endif
_Static_assert(
    sizeof(embrBootEspidfHandoff_t) <=
        CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC_SIZE,
    "CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC_SIZE is too small for the handoff"
);

/* ==== Private Macros ====================================================== */

/** ESP-IDF's software reset hint (esp_system reset_reason.c). */
#define ESP_HINT_VALID 0x80000000UL
#define ESP_HINT_MASK  0x7FFFUL
#define ESP_HINT_SHIFT 16U
/** esp_reset_reason_t values (esp_system.h) the hint can hold. */
#define ESP_HINT_PANIC    4U
#define ESP_HINT_INT_WDT  5U
#define ESP_HINT_TASK_WDT 6U
#define ESP_HINT_WDT      7U
/** Chip reset reasons (`soc/reset_reasons.h`): the names differ between
 *  chips, the numbers do not. */
#define ESP_RST_POWER_ON   0x01U
#define ESP_RST_CORE_SW    0x03U
#define ESP_RST_DEEP_SLEEP 0x05U
#define ESP_RST_CORE_MWDT0 0x07U
#define ESP_RST_CORE_MWDT1 0x08U
#define ESP_RST_CORE_RWDT  0x09U
#define ESP_RST_CPU_MWDT0  0x0BU
#define ESP_RST_CPU_SW     0x0CU
#define ESP_RST_CPU_RWDT   0x0DU
#define ESP_RST_BROWN_OUT  0x0FU
#define ESP_RST_SYS_RWDT   0x10U
#define ESP_RST_CPU_MWDT1  0x11U
#define ESP_RST_SUPER_WDT  0x12U
#define ESP_RST_CPU_LOCKUP 0x1AU

/* ==== Private Variables =================================================== */

#if defined(BOOTLOADER_BUILD)
/** The millisecond clock: CPU cycles, extended past 32 bits by polling. */
static uint64_t s_cycleBase   = 0U;
static uint32_t s_lastCycles  = 0U;
static uint32_t s_cyclesPerMs = 0U;
#endif

/* ==== Private Function Implementations ==================================== */

static uint32_t
s_hintCause
(
    void
)
{
    const uint32_t hint = REG_READ(RTC_RESET_CAUSE_REG);
    const uint32_t low  = hint & ESP_HINT_MASK;
    if (((hint & ESP_HINT_VALID) == 0U) ||
        (((hint >> ESP_HINT_SHIFT) & ESP_HINT_MASK) != low))
    {
        return 0U;
    }
    switch (low)
    {
        case ESP_HINT_PANIC: return EMBR_LITE_RESET_LOCKUP;
        case ESP_HINT_INT_WDT:
        case ESP_HINT_TASK_WDT:
        case ESP_HINT_WDT: return EMBR_LITE_RESET_WATCHDOG;
        default: return 0U;
    }
}

/* ==== Public Function Implementations ===================================== */

embrBootEspidfHandoff_t *
embrBootEspidfHandoff
(
    void
)
{
    return (embrBootEspidfHandoff_t *)(void *)
        bootloader_common_get_rtc_retain_mem()
            ->custom;
}

void
embrLiteChipWatchdogStart
(
    uint32_t timeoutMs
)
{
    wdt_hal_context_t rwdt = RWDT_HAL_CONTEXT_DEFAULT();
    const uint32_t    ticks =
        (uint32_t)(((uint64_t)timeoutMs * rtc_clk_slow_freq_get_hz()) / 1000U);
    wdt_hal_write_protect_disable(&rwdt);
    wdt_hal_disable(&rwdt);
    wdt_hal_config_stage(
        &rwdt, WDT_STAGE0, ticks, WDT_STAGE_ACTION_RESET_SYSTEM
    );
    wdt_hal_enable(&rwdt);
    wdt_hal_feed(&rwdt);
    wdt_hal_write_protect_enable(&rwdt);
}

void
embrLiteChipWatchdogKick
(
    void
)
{
    wdt_hal_context_t rwdt = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&rwdt);
    wdt_hal_feed(&rwdt);
    wdt_hal_write_protect_enable(&rwdt);
}

uint32_t
embrLiteChipTakeResetCause
(
    void
)
{
    uint32_t cause = 0U;
    switch ((uint32_t)esp_rom_get_reset_reason(0))
    {
        case ESP_RST_POWER_ON:
        case ESP_RST_BROWN_OUT: cause = EMBR_LITE_RESET_POWER; break;
        case ESP_RST_CORE_SW:
        case ESP_RST_CPU_SW: cause = EMBR_LITE_RESET_SOFTWARE; break;
        case ESP_RST_CORE_MWDT0:
        case ESP_RST_CORE_MWDT1:
        case ESP_RST_CORE_RWDT:
        case ESP_RST_CPU_MWDT0:
        case ESP_RST_CPU_MWDT1:
        case ESP_RST_CPU_RWDT:
        case ESP_RST_SYS_RWDT:
        case ESP_RST_SUPER_WDT: cause = EMBR_LITE_RESET_WATCHDOG; break;
        case ESP_RST_DEEP_SLEEP: cause = EMBR_LITE_RESET_WAKE; break;
        case ESP_RST_CPU_LOCKUP: cause = EMBR_LITE_RESET_LOCKUP; break;
        default: cause = EMBR_LITE_RESET_PIN; break;
    }
    /* ESP-IDF restarts in software after a panic or one of its own watchdogs:
     * its hint tells those apart from a plain restart. */
    if ((cause & EMBR_LITE_RESET_POWER) == 0U)
    {
        const uint32_t hinted = s_hintCause();
        if (hinted != 0U)
        {
            cause = hinted;
        }
    }
    REG_WRITE(RTC_RESET_CAUSE_REG, 0U);
    return cause;
}

uint32_t
embrLiteChipKeptWord
(
    void
)
{
    return embrBootEspidfHandoff()->mailbox.reserved[0];
}

void
embrLiteChipKeepWord
(
    uint32_t word
)
{
    embrBootEspidfHandoff()->mailbox.reserved[0] = word;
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
    (void)memset(uidOut, 0, 12U);
#if !defined(BOOTLOADER_BUILD)
    uint8_t mac[6] = {0};
    (void)esp_efuse_mac_get_default(mac);
    (void)memcpy(uidOut, mac, sizeof mac);
    for (uint32_t i = 0U; i < 6U; ++i)
    {
        uidOut[6U + i] = (uint8_t)(mac[i] ^ 0xA5U);
    }
#endif
}

bool
embrLiteChipFlashRead
(
    uint32_t address,
    void    *pOut,
    size_t   len
)
{
    return bootloader_flash_read(address, pOut, len, false) == ESP_OK;
}

uint32_t
embrLiteChipCrc
(
    uint32_t address,
    uint32_t len
)
{
    /* CRC-32/MPEG-2 over 32-bit little-endian words (matching
     * embrBootImageCrc32Update()). */
    uint32_t crc = 0xFFFFFFFFUL;
    uint8_t  chunk[256];
    uint32_t done = 0U;
    while ((done + 4U) <= len)
    {
        uint32_t n = len - done;
        n          = (n > sizeof chunk) ? (uint32_t)sizeof chunk : (n & ~3UL);
        if (!embrLiteChipFlashRead(address + done, chunk, n))
        {
            return 0U;
        }
        for (uint32_t i = 0U; i < n; i += 4U)
        {
            const uint32_t word  = (uint32_t)chunk[i] |
                                   ((uint32_t)chunk[i + 1U] << 8U) |
                                   ((uint32_t)chunk[i + 2U] << 16U) |
                                   ((uint32_t)chunk[i + 3U] << 24U);
            crc                 ^= word;
            for (uint32_t bit = 0U; bit < 32U; ++bit)
            {
                crc = ((crc & 0x80000000UL) != 0UL)
                          ? ((crc << 1U) ^ 0x04C11DB7UL)
                          : (crc << 1U);
            }
        }
        done += n;
    }
    return crc;
}

uint32_t
embrLiteChipOptionBytes
(
    void
)
{
    /* No read-out protection or brown-out options to report as set. */
    return 0U;
}

_Noreturn void
embrLiteChipReset
(
    void
)
{
#if defined(BOOTLOADER_BUILD)
    esp_rom_software_reset_system();
#else
    esp_restart();
#endif
    for (;;)
    {
    }
}

void
embrLiteClockStartAtReset
(
    void
)
{
#if defined(BOOTLOADER_BUILD)
    s_cyclesPerMs = esp_rom_get_cpu_ticks_per_us() * 1000U;
    s_lastCycles  = esp_cpu_get_cycle_count();
    s_cycleBase   = 0U;
#endif
}

bool
embrLiteClockInit
(
    const embrLiteClock_t *pClock
)
{
    (void)pClock;
    return true;
}

uint32_t
embrLiteClockNowMs
(
    void
)
{
#if defined(BOOTLOADER_BUILD)
    if (s_cyclesPerMs == 0U)
    {
        embrLiteClockStartAtReset();
    }
    const uint32_t now  = esp_cpu_get_cycle_count();
    s_cycleBase        += (uint32_t)(now - s_lastCycles);
    s_lastCycles        = now;
    return (uint32_t)(s_cycleBase / s_cyclesPerMs);
#else
    return (uint32_t)(esp_timer_get_time() / 1000);
#endif
}

void
embrLiteClockDelayMs
(
    uint32_t ms
)
{
    for (uint32_t i = 0U; i < ms; ++i)
    {
        esp_rom_delay_us(1000U);
    }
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
    const uint32_t gpio = pBtn->pin.gpio;
    esp_rom_gpio_pad_select_gpio(gpio);
    gpio_ll_output_disable(&GPIO, gpio);
    gpio_ll_input_enable(&GPIO, gpio);
    if (pBtn->bActiveLow)
    {
        gpio_ll_pulldown_dis(&GPIO, gpio);
        gpio_ll_pullup_en(&GPIO, gpio);
    }
    else
    {
        gpio_ll_pullup_dis(&GPIO, gpio);
        gpio_ll_pulldown_en(&GPIO, gpio);
    }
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
    gpio_ll_pullup_dis(&GPIO, pBtn->pin.gpio);
    gpio_ll_pulldown_dis(&GPIO, pBtn->pin.gpio);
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
    const bool bLevel = gpio_ll_get_level(&GPIO, pBtn->pin.gpio) != 0;
    return pBtn->bActiveLow ? !bLevel : bLevel;
}
