/**
 * @file chip.c
 * @brief Why an ESP32 started, its MAC address, and resetting it.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>
#include <esp_mac.h>
#include <esp_system.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define UNIQUE_ID_BYTES 6U

/* ==== Function Implementations ============================================ */

embrHalResetCause_t
embrHalSystemResetCause
(
    void
)
{
    switch (esp_reset_reason())
    {
        case ESP_RST_POWERON:
        case ESP_RST_BROWNOUT: return EMBR_HAL_RESET_POWER;
        case ESP_RST_EXT: return EMBR_HAL_RESET_PIN;
        case ESP_RST_SW: return EMBR_HAL_RESET_SOFTWARE;
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return EMBR_HAL_RESET_WATCHDOG;
        case ESP_RST_DEEPSLEEP: return EMBR_HAL_RESET_WAKE;
        default: return EMBR_HAL_RESET_UNKNOWN; // A panic, for one
    }
}

_Noreturn void
embrHalSystemReset
(
    void
)
{
    esp_restart();
}

size_t
embrHalSystemUniqueId
(
    uint8_t *pOut,
    size_t   len
)
{
    if (pOut == NULL)
    {
        return 0U;
    }
    uint8_t      id[UNIQUE_ID_BYTES] = {0U};
    const size_t count               = (len < sizeof id) ? len : sizeof id;
    if (esp_efuse_mac_get_default(id) != ESP_OK)
    {
        return 0U;
    }
    (void)memcpy(pOut, id, count);
    return count;
}
