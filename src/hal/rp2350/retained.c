/**
 * @file retained.c
 * @brief `embr/hal/retained.h` on the RP2350: POWMAN's scratch registers, which need no
 *        password and which only the loss of power clears.
 */

/* ==== Application Includes ================================================ */
#include "../irq/retained.h"

/* ==== Library Includes ==================================================== */
#include <hardware/structs/powman.h>

/* ==== Constants =========================================================== */

#define COUNT 7U /**< The last is Embr Boot's. */

/* ==== Forward Declarations ================================================ */

static uint32_t s_read(uint32_t index);
static void     s_write(uint32_t index, uint32_t value);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalRetainedPort_t embrHalChipRetainedPort = {
    .count = COUNT,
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
    return powman_hw->scratch[index];
}

static void
s_write
(
    uint32_t index,
    uint32_t value
)
{
    powman_hw->scratch[index] = value;
}
