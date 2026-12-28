/**
 * @file power.c
 * @brief embrHalSleep() on the ESP32s: `CLOCKS` is ESP-IDF's light sleep, which stops the
 *        other core, sets the clocks up again and puts `esp_timer` right.
 */

/* ==== Application Includes ================================================ */
#include "../irq/power.h"
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "pin_route.h"

/* ==== System Includes ===================================================== */
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_cpu.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <hal/wdt_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

/** ESP-IDF wakes early by what it takes to come back, which it measures; this is what's left. */
#define LATENCY_US 500U
/** From off to the program, through both bootloaders and ESP-IDF's start. */
#define OFF_LATENCY_US 500000U
/** The least it sleeps for, to begin with; see s_leastUs. */
#define WORTH_US 4500U
/** By how much more than what ESP-IDF has refused. */
#define STEP_US 500U
/** ESP-IDF measures the slow clock before each sleep. */
#define ERROR_PERMILLE 5U

/* ==== Forward Declarations ================================================ */

static bool
s_pinCanWake(const embrHalWakePin_t *pPin, embrHalSleepLevel_t level);
static bool s_limits(embrHalSleepLevel_t level, embrHalSleepLimits_t *pLimits);
static uint64_t s_mostUs(embrHalSleepLevel_t level);
static bool     s_prepare(const embrHalSleepConfig_t *pCfg);
static bool     s_isPinActive(const embrHalWakePin_t *pPin);
static void     s_stopCore(void);
static uint64_t
s_stopClocks(const embrHalSleepConfig_t *pCfg, uint64_t us, bool *pTimeUp);
static uint64_t s_nextTimerUs(void);
static void     s_kick(void);
static bool
s_lastWake(const embrHalSleepConfig_t *pCfg, embrHalSleepResult_t *pResult);
static void s_releasePin(gpio_num_t pin);
static bool s_turnOff(const embrHalSleepConfig_t *pCfg, uint64_t us);
static void s_armPins(const embrHalSleepConfig_t *pCfg, bool bArmed);

/* ==== Static Variables ==================================================== */

/** ESP-IDF refuses what is shorter than the way down and back, which it measures: 5 to 8 ms. */
static uint32_t s_leastUs = WORTH_US;

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalPowerPort_t embrHalChipPowerPort = {
    .pIrq        = &embrHalChipIrqPort,
    .pinCanWake  = s_pinCanWake,
    .limits      = s_limits,
    .mostUs      = s_mostUs,
    .prepare     = s_prepare,
    .isPinActive = s_isPinActive,
    .stopCore    = s_stopCore,
    .stopClocks  = s_stopClocks,
    .nextTimerUs = s_nextTimerUs,
    .kick        = s_kick,
    .turnOff     = s_turnOff,
    .lastWake    = s_lastWake,
};

/* ==== Static Function Implementations: The Port =========================== */

static bool
s_pinCanWake
(
    const embrHalWakePin_t *pPin,
    embrHalSleepLevel_t     level
)
{
    return embrHalEspIdfPinIsValid(pPin->pin) &&
           (level != EMBR_HAL_SLEEP_OFF || esp_sleep_is_valid_wakeup_gpio((
                                               gpio_num_t
                                           )embrHalPinNumber(pPin->pin)));
}

static bool
s_limits
(
    embrHalSleepLevel_t   level,
    embrHalSleepLimits_t *pLimits
)
{
    if (level == EMBR_HAL_SLEEP_CORE)
    {
        *pLimits = (embrHalSleepLimits_t){.latencyUs = 1U};
        return true;
    }
    if (level == EMBR_HAL_SLEEP_OFF)
    {
        *pLimits = (embrHalSleepLimits_t){
            .latencyUs          = OFF_LATENCY_US,
            .clockErrorPermille = ERROR_PERMILLE,
        };
        return true;
    }
    *pLimits = (embrHalSleepLimits_t){
        .leastUs            = s_leastUs,
        .latencyUs          = LATENCY_US,
        .clockErrorPermille = ERROR_PERMILLE,
    };
    return true;
}

/** @brief The watchdog stands still in sleep; s_kick() sees to it. */
static uint64_t
s_mostUs
(
    embrHalSleepLevel_t level
)
{
    (void)level;
    return EMBR_HAL_POWER_NO_TIME;
}

static bool
s_prepare
(
    const embrHalSleepConfig_t *pCfg
)
{
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        // Not by gpio_config(), which prints a line each time
        const gpio_num_t pin = (gpio_num_t)embrHalPinNumber(pCfg->pPins[i].pin);
        s_releasePin(pin);
        if (gpio_set_direction(pin, GPIO_MODE_INPUT) != ESP_OK ||
            !embrHalEspIdfPinTune(
                pCfg->pPins[i].pin, pCfg->pPins[i].pull, EMBR_HAL_GPIO_SPEED_LOW
            ))
        {
            return false;
        }
    }
    return true;
}

static bool
s_isPinActive
(
    const embrHalWakePin_t *pPin
)
{
    return (gpio_get_level((gpio_num_t)embrHalPinNumber(pPin->pin)) != 0) ==
           pPin->bHigh;
}

/** @brief Outside of the lock: it's a critical section of FreeRTOS, in which no other task may
 *         run, as one does when an interrupt wakes it. An interrupt just before the wait is
 *         noticed one tick late. */
static void
s_stopCore
(
    void
)
{
    embrHalChipUnlock(0U);
    esp_cpu_wait_for_intr();
    (void)embrHalChipLock();
}

static uint64_t
s_stopClocks
(
    const embrHalSleepConfig_t *pCfg,
    uint64_t                    us,
    bool                       *pTimeUp
)
{
    const int64_t enterUs = esp_timer_get_time();
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    if (us != EMBR_HAL_POWER_NO_TIME)
    {
        (void)esp_sleep_enable_timer_wakeup(us);
    }
    s_armPins(pCfg, true);
    if (embrHalSleepClock != NULL)
    {
        embrHalSleepClock->pause();
    }

    // It refuses if a pin has its level already.
    const int64_t   startUs = esp_timer_get_time();
    const esp_err_t status  = esp_light_sleep_start();
    const uint64_t  sleptUs = (uint64_t)(esp_timer_get_time() - startUs);

    // Refused is no reason to return either: the shared code looks at the pins, and again at
    // the time.
    *pTimeUp = status != ESP_OK || (esp_sleep_get_wakeup_causes() &
                                    (1UL << ESP_SLEEP_WAKEUP_TIMER)) != 0U;
    if (status == ESP_ERR_SLEEP_TOO_SHORT_SLEEP_DURATION)
    {
        s_leastUs = (uint32_t)us + LATENCY_US + STEP_US;
    }
    s_armPins(pCfg, false);
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    if (embrHalSleepClock != NULL)
    {
        embrHalSleepClock->resume(sleptUs);
    }
    return (uint64_t)(esp_timer_get_time() - enterUs);
}

static uint64_t
s_nextTimerUs
(
    void
)
{
    return embrHalSleepClock != NULL ? embrHalSleepClock->nextTimerUs()
                                     : EMBR_HAL_POWER_NO_TIME;
}

static void
s_kick
(
    void
)
{
    wdt_hal_context_t watchdog = RWDT_HAL_CONTEXT_DEFAULT();
    if (!wdt_hal_is_enabled(&watchdog))
    {
        return;
    }
    wdt_hal_write_protect_disable(&watchdog);
    rwdt_ll_set_pause_in_sleep_en(
        watchdog.rwdt_dev, true
    ); // Or it would bite in a long one
    wdt_hal_feed(&watchdog);
    wdt_hal_write_protect_enable(&watchdog);
}

/** @brief ESP-IDF's deep sleep, which keeps the RTC and its memory. */
static bool
s_turnOff
(
    const embrHalSleepConfig_t *pCfg,
    uint64_t                    us
)
{
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    bool bArmed = us == EMBR_HAL_POWER_NO_TIME ||
                  esp_sleep_enable_timer_wakeup(us) == ESP_OK;
    for (uint8_t i = 0U; i < pCfg->pinCount && bArmed; ++i)
    {
        const embrHalWakePin_t *pPin = &pCfg->pPins[i];
        const gpio_num_t        pin  = (gpio_num_t)embrHalPinNumber(pPin->pin);
        // The pad's other half, with pulls of its own, which need their power
        (void)rtc_gpio_init(pin);
        (void)rtc_gpio_set_direction(pin, RTC_GPIO_MODE_INPUT_ONLY);
        (void)(pPin->pull == EMBR_HAL_GPIO_PULL_UP ? rtc_gpio_pullup_en(pin)
                                                   : rtc_gpio_pullup_dis(pin));
        (void)(pPin->pull == EMBR_HAL_GPIO_PULL_DOWN
                   ? rtc_gpio_pulldown_en(pin)
                   : rtc_gpio_pulldown_dis(pin));
        if (pPin->pull != EMBR_HAL_GPIO_PULL_NONE)
        {
            (void)esp_sleep_pd_config(
                ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON
            );
        }
        // The ESP32-S3 takes one level for all of them
        bArmed =
            esp_sleep_enable_ext1_wakeup_io(
                1ULL << (uint32_t)pin,
                pPin->bHigh ? ESP_EXT1_WAKEUP_ANY_HIGH : ESP_EXT1_WAKEUP_ANY_LOW
            ) == ESP_OK;
    }
    if (bArmed)
    {
        (void)esp_deep_sleep_try_to_start(); // Refuses if a pin was faster
    }
    (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        s_releasePin((gpio_num_t)embrHalPinNumber(pCfg->pPins[i].pin));
    }
    return bArmed && s_prepare(pCfg);
}

static bool
s_lastWake
(
    const embrHalSleepConfig_t *pCfg,
    embrHalSleepResult_t       *pResult
)
{
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP)
    {
        return false;
    }
    const uint32_t causes = esp_sleep_get_wakeup_causes();
    const uint64_t pins   = esp_sleep_get_ext1_wakeup_status();
    pResult->wokenBy =
        ((causes & (1UL << ESP_SLEEP_WAKEUP_TIMER)) != 0U ? EMBR_HAL_WAKE_TIME
                                                          : 0U) |
        ((causes & (1UL << ESP_SLEEP_WAKEUP_EXT1)) != 0U ? EMBR_HAL_WAKE_PIN
                                                         : 0U);
    for (uint8_t i = 0U; pCfg != NULL && i < pCfg->pinCount; ++i)
    {
        const uint32_t pin  = embrHalPinNumber(pCfg->pPins[i].pin);
        pResult->pins      |= ((pins >> pin) & 1U) != 0U ? 1UL << i : 0U;
        s_releasePin((gpio_num_t)pin);
    }
    return true;
}

/** @brief From the RTC, which holds a pin that could have woken the chip, back to the GPIOs. */
static void
s_releasePin
(
    gpio_num_t pin
)
{
    if (rtc_gpio_is_valid_gpio(pin))
    {
        (void)rtc_gpio_hold_dis(pin);
        (void)rtc_gpio_deinit(pin);
    }
}

/* ==== Static Function Implementations: What Wakes ========================= */

static void
s_armPins
(
    const embrHalSleepConfig_t *pCfg,
    bool                        bArmed
)
{
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        const gpio_num_t pin = (gpio_num_t)embrHalPinNumber(pCfg->pPins[i].pin);
        if (bArmed)
        {
            (void)gpio_wakeup_enable(
                pin, pCfg->pPins[i].bHigh ? GPIO_INTR_HIGH_LEVEL
                                          : GPIO_INTR_LOW_LEVEL
            );
        }
        else
        {
            (void)gpio_wakeup_disable(pin);
        }
    }
    if (bArmed && pCfg->pinCount != 0U)
    {
        (void)esp_sleep_enable_gpio_wakeup();
    }
}
