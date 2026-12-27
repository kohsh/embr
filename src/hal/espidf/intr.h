/**
 * @file intr.h
 * @brief A peripheral's interrupt, from the HAL's priority to ESP-IDF's allocator.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <esp_err.h>
#include <esp_intr_alloc.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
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

/** @brief That level as a flag of esp_intr_alloc(). */
static inline int
embrHalEspIdfIntrFlags(
    uint32_t irqPrio
)
{
    return ESP_INTR_FLAG_LEVEL1 << (embrHalEspIdfIntrLevel(irqPrio) - 1);
}

/**
 * @brief Gives the interrupt back: before the object that its handler uses is made anew.
 * @param pIntr What embrHalEspIdfIntrOpen() stored, or NULL in it.
 */
static inline void
embrHalEspIdfIntrClose(
    intr_handle_t *pIntr
)
{
    if (*pIntr != NULL)
    {
        (void)esp_intr_free(*pIntr);
        *pIntr = NULL;
    }
}

/** @brief Has @p handler called for @p source, instead of whoever had it. */
static inline bool
embrHalEspIdfIntrOpen(
    intr_handle_t *pIntr,
    int            source,
    int            flags,
    intr_handler_t handler,
    void          *pArg
)
{
    embrHalEspIdfIntrClose(pIntr);
    return esp_intr_alloc(source, flags, handler, pArg, pIntr) == ESP_OK;
}
