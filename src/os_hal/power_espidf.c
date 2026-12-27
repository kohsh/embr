/**
 * @file power_espidf.c
 * @brief ESP-IDF's automatic light sleep: its idle task does the work, and asks here whether
 *        it may.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>
#include <embr/hal/timer.h>
#include <embr/os_hal/power.h>

/* ==== System Includes ===================================================== */
#include <freertos/FreeRTOS.h> // Before any that brings parts of it

#include <driver/gpio.h>
#include <esp_freertos_hooks.h>
#include <esp_pm.h>
#include <esp_private/esp_clk.h>
#include <esp_private/pm_impl.h>
#include <esp_sleep.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>

/* ==== Static Variables ==================================================== */

#if CONFIG_FREERTOS_USE_TICKLESS_IDLE
static embrOsHalPowerPolicy_t s_policy;
static volatile bool          s_bOn    = false;
static bool                   s_bHooks = false;
static bool s_bTold = false; /**< Of the pins that are active now. */

/* ==== Forward Declarations ================================================ */

static bool     s_mustStayAwake(void);
static bool     s_onIdle(void);
static uint32_t s_activePins(void);
static void     s_armPins(bool bArmed);
#endif

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsHalPowerStart
(
    const embrOsHalPowerPolicy_t *pPolicy
)
{
#if !CONFIG_FREERTOS_USE_TICKLESS_IDLE
    (void)pPolicy;
    return EMBR_OS_UNSUPPORTED;
#else
    if (pPolicy == NULL || pPolicy->deepest == EMBR_HAL_SLEEP_OFF ||
        embrHalClockUs() == 0U)
    {
        return EMBR_OS_INVALID;
    }
    const embrHalSleepConfig_t config = {
        .deepest     = pPolicy->deepest,
        .wakeAfterMs = 1000U,
        .pPins       = pPolicy->pPins,
        .pinCount    = pPolicy->pinCount,
    };
    if (embrHalSleepCheck(&config) != EMBR_HAL_OK)
    {
        return EMBR_OS_INVALID;
    }
    embrOsHalPowerStop();
    s_policy = *pPolicy;
    if (!s_bHooks)
    {
        if (esp_pm_register_skip_light_sleep_callback(s_mustStayAwake) !=
                ESP_OK ||
            esp_register_freertos_idle_hook_for_cpu(s_onIdle, 0U) != ESP_OK)
        {
            return EMBR_OS_NO_MEMORY;
        }
        s_bHooks = true;
    }
    s_armPins(true);
    // The processor's speed stays: only the clocks' standstill is Embr's business.
    const int             mhz = esp_clk_cpu_freq() / 1000000;
    const esp_pm_config_t pm  = {
        .max_freq_mhz       = mhz,
        .min_freq_mhz       = mhz,
        .light_sleep_enable = pPolicy->deepest == EMBR_HAL_SLEEP_CLOCKS,
    };
    if (esp_pm_configure(&pm) != ESP_OK)
    {
        s_armPins(false);
        return EMBR_OS_UNSUPPORTED;
    }
    s_bOn = true;
    return EMBR_OS_OK;
#endif
}

void
embrOsHalPowerStop
(
    void
)
{
#if CONFIG_FREERTOS_USE_TICKLESS_IDLE
    if (s_bOn)
    {
        s_bOn = false; // From here on s_mustStayAwake() keeps it from sleeping
        s_armPins(false);
    }
#endif
}

/* ==== Static Function Implementations ===================================== */

#if CONFIG_FREERTOS_USE_TICKLESS_IDLE

/** @brief Asked by the idle task with interrupts off, each time before it sleeps. */
static bool
s_mustStayAwake
(
    void
)
{
    // With a pin at its level it would wake at once, again and again, and s_onIdle() would
    // hardly get to say so.
    return !s_bOn || embrHalSleepDeepest() == EMBR_HAL_SLEEP_CORE ||
           s_activePins() != 0U;
}

/** @brief In the idle task, after each wake-up. True: the core may stop until an interrupt. */
static bool
s_onIdle
(
    void
)
{
    const uint32_t pins = s_bOn ? s_activePins() : 0U;
    if (pins == 0U)
    {
        s_bTold = false;
    }
    else if (!s_bTold && s_policy.onPin != NULL)
    {
        s_bTold                           = true;
        const embrHalSleepResult_t result = {
            .level   = EMBR_HAL_SLEEP_CLOCKS,
            .wokenBy = EMBR_HAL_WAKE_PIN,
            .pins    = pins,
        };
        s_policy.onPin(s_policy.pCtx, &result);
    }
    return true;
}

static uint32_t
s_activePins
(
    void
)
{
    uint32_t pins = 0U;
    for (uint8_t i = 0U; i < s_policy.pinCount; ++i)
    {
        const embrHalWakePin_t *pPin = &s_policy.pPins[i];
        const int               level =
            gpio_get_level((gpio_num_t)embrHalPinNumber(pPin->pin));
        pins |= ((level != 0) == pPin->bHigh) ? 1UL << i : 0U;
    }
    return pins;
}

static void
s_armPins
(
    bool bArmed
)
{
    for (uint8_t i = 0U; i < s_policy.pinCount; ++i)
    {
        const embrHalWakePin_t *pPin = &s_policy.pPins[i];
        const gpio_num_t        pin  = (gpio_num_t)embrHalPinNumber(pPin->pin);
        if (!bArmed)
        {
            (void)gpio_wakeup_disable(pin);
            continue;
        }
        (void)gpio_set_direction(pin, GPIO_MODE_INPUT);
        (void)gpio_set_pull_mode(
            pin, pPin->pull == EMBR_HAL_GPIO_PULL_UP     ? GPIO_PULLUP_ONLY
                 : pPin->pull == EMBR_HAL_GPIO_PULL_DOWN ? GPIO_PULLDOWN_ONLY
                                                         : GPIO_FLOATING
        );
        (void)gpio_wakeup_enable(
            pin, pPin->bHigh ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL
        );
    }
    if (bArmed && s_policy.pinCount != 0U)
    {
        (void)esp_sleep_enable_gpio_wakeup();
    }
}

#endif
