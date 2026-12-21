/**
 * @file mmio.h
 * @brief Volatile memory-mapped I/O and flash read/zero helpers.
 *
 * Avoids stripping `volatile` with standard `memcpy()` / `memset()` on
 * hardware-mapped regions (USB DPRAM, programmed flash windows).
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Inline MMIO Helpers ================================================= */

/**
 * @brief Copies @p len bytes from memory-mapped address @p srcAddr into @p pDst
 *        using volatile byte loads (prevents compiler caching across flash
 *        program/erase operations).
 * @since hal 2.1.0
 */
static inline void
embrHalMmioCopyRead(
    uint8_t  *pDst,
    uintptr_t srcAddr,
    size_t    len
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    const volatile uint8_t *pSrc = (const volatile uint8_t *)srcAddr;
    for (size_t i = 0U; i < len; ++i)
    {
        pDst[i] = pSrc[i];
    }
}

/**
 * @brief Zeroes @p byteLen bytes of 32-bit-aligned hardware memory at @p pDst
 *        using volatile 32-bit stores (safe for peripheral SRAM / DPRAM without
 *        stripping `volatile` via `memset()`).
 * @since hal 2.1.0
 */
static inline void
embrHalMmioZero32(
    volatile void *pDst,
    size_t         byteLen
)
{
    volatile uint32_t *pWords = (volatile uint32_t *)pDst;
    const size_t       count  = byteLen / sizeof(uint32_t);
    for (size_t i = 0U; i < count; ++i)
    {
        pWords[i] = 0U;
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
