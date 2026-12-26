/**
 * @file rng.c
 * @brief Random numbers from the chip's generator. It is random only while something
 *        feeds it noise: without a radio that is the ADC, which ESP-IDF sets up for it.
 */

/* ==== Application Includes ================================================ */
#include "../rng/rng_source.h"
#include "adc_claim.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== System Includes ===================================================== */
#include <bootloader_random.h>
#include <esp_random.h>

/* ==== Forward Declarations ================================================ */

static embrHalStatus_t s_start(void);
static embrHalStatus_t s_word(uint32_t *pWord, uint32_t withinMs);
static void            s_end(void);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalRngPort_t embrHalChipRngPort = {
    .start          = s_start,
    .word           = s_word,
    .end            = s_end,
    .bStartEachTime = true, // The ADC is for others in between
    .nowMs          = embrHalSystemGetTickMs,
};

/* ==== Static Function Implementations ===================================== */

static embrHalStatus_t
s_start
(
    void
)
{
    if (!embrHalEspIdfAdcClaim())
    {
        return EMBR_HAL_BUSY;
    }
    bootloader_random_enable();
    return EMBR_HAL_OK;
}

/** @brief esp_random() itself waits until enough noise has come in, a few microseconds. */
static embrHalStatus_t
s_word
(
    uint32_t *pWord,
    uint32_t  withinMs
)
{
    (void)withinMs;
    *pWord = esp_random();
    return EMBR_HAL_OK;
}

static void
s_end
(
    void
)
{
    bootloader_random_disable();
    embrHalEspIdfAdcRelease();
}
