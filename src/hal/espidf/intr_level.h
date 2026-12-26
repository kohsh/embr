/**
 * @file intr_level.h
 * @brief Interrupt priorities, from the HAL's to ESP-IDF's.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Inline Functions ==================================================== */

/** @brief 0 (most urgent) to 15 as ESP-IDF's levels for C handlers, 3 to 1. */
static inline int
embrHalEspIdfIntrLevel(
    uint32_t irqPrio
)
{
    if (irqPrio <= 5U)
    {
        return 3;
    }
    return irqPrio <= 10U ? 2 : 1;
}
