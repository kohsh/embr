/**
 * @file retained.c
 * @brief `embr/hal/retained.h` on the ESP32s: a piece of the RTC's memory that ESP-IDF doesn't
 *        clear at a start.
 */

/* ==== Application Includes ================================================ */
#include "../irq/retained.h"

/* ==== Library Includes ==================================================== */
#include <esp_attr.h>

/* ==== Constants =========================================================== */

#define WORDS 32U

/* ==== Static Variables ==================================================== */

static RTC_NOINIT_ATTR volatile uint32_t s_words[WORDS];

/* ==== Forward Declarations ================================================ */

static uint32_t s_read(uint32_t index);
static void     s_write(uint32_t index, uint32_t value);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalRetainedPort_t embrHalChipRetainedPort = {
    .count = WORDS,
    .read  = s_read,
    .write = s_write,
};

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_read
(
    uint32_t index
)
{
    return s_words[index];
}

static void
s_write
(
    uint32_t index,
    uint32_t value
)
{
    s_words[index] = value;
}
