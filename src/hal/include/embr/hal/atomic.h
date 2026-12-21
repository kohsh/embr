/**
 * @file atomic.h
 * @brief Portable acquire/release atomic operations and fences for ISR and
 *        multi-core SMP synchronization (C11 / C++20, GCC/Clang/MSVC).
 *
 * Operates directly on `volatile`-qualified scalar fields so public device
 * structs stay binary- and header-compatible with C++20 hosts and MSVC while
 * still emitting proper hardware memory fences and atomic RMW instructions on
 * ARM Cortex-M, RISC-V, Xtensa, and x86/ARM64 hosts.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Inline Atomic Operations ============================================ */

#ifdef _MSC_VER

/**
 * @brief Acquire-ordered atomic load of a `uint16_t`.
 * @since hal 2.1.0
 */
static inline uint16_t
embrHalAtomicLoadU16Acq(
    const volatile uint16_t *pVal
)
{
    uint16_t val = *pVal;
    _ReadWriteBarrier();
    return val;
}

/**
 * @brief Release-ordered atomic store of a `uint16_t`.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicStoreU16Rel(
    volatile uint16_t *pVal,
    uint16_t           val
)
{
    _ReadWriteBarrier();
    *pVal = val;
}

/**
 * @brief Acquire-ordered atomic load of a `uint32_t`.
 * @since hal 2.1.0
 */
static inline uint32_t
embrHalAtomicLoadU32Acq(
    const volatile uint32_t *pVal
)
{
    uint32_t val = *pVal;
    _ReadWriteBarrier();
    return val;
}

/**
 * @brief Release-ordered atomic store of a `uint32_t`.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicStoreU32Rel(
    volatile uint32_t *pVal,
    uint32_t           val
)
{
    _ReadWriteBarrier();
    *pVal = val;
}

/**
 * @brief Atomic acquire-release bitwise OR on a `uint32_t`; returns previous
 *        value.
 * @since hal 2.1.0
 */
static inline uint32_t
embrHalAtomicFetchOrU32(
    volatile uint32_t *pVal,
    uint32_t           bits
)
{
    return (uint32_t)_InterlockedOr((volatile long *)pVal, (long)bits);
}

/**
 * @brief Atomic acquire-release exchange of a `uint32_t`; returns previous
 *        value.
 * @since hal 2.1.0
 */
static inline uint32_t
embrHalAtomicExchangeU32(
    volatile uint32_t *pVal,
    uint32_t           val
)
{
    return (uint32_t)_InterlockedExchange((volatile long *)pVal, (long)val);
}

/**
 * @brief Acquire-ordered atomic load of a `bool`.
 * @since hal 2.1.0
 */
static inline bool
embrHalAtomicLoadBoolAcq(
    const volatile bool *pVal
)
{
    bool val = *pVal;
    _ReadWriteBarrier();
    return val;
}

/**
 * @brief Release-ordered atomic store of a `bool`.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicStoreBoolRel(
    volatile bool *pVal,
    bool           val
)
{
    _ReadWriteBarrier();
    *pVal = val;
}

/**
 * @brief Acquire memory fence.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicFenceAcq(
    void
)
{
    _ReadWriteBarrier();
}

/**
 * @brief Release memory fence.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicFenceRel(
    void
)
{
    _ReadWriteBarrier();
}

#else

/**
 * @brief Acquire-ordered atomic load of a `uint16_t`.
 * @since hal 2.1.0
 */
static inline uint16_t
embrHalAtomicLoadU16Acq(
    const volatile uint16_t *pVal
)
{
    return __atomic_load_n(pVal, __ATOMIC_ACQUIRE);
}

/**
 * @brief Release-ordered atomic store of a `uint16_t`.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicStoreU16Rel(
    /* NOLINTNEXTLINE(readability-non-const-parameter) */
    volatile uint16_t *pVal,
    uint16_t           val
)
{
    __atomic_store_n(pVal, val, __ATOMIC_RELEASE);
}

/**
 * @brief Acquire-ordered atomic load of a `uint32_t`.
 * @since hal 2.1.0
 */
static inline uint32_t
embrHalAtomicLoadU32Acq(
    const volatile uint32_t *pVal
)
{
    return __atomic_load_n(pVal, __ATOMIC_ACQUIRE);
}

/**
 * @brief Release-ordered atomic store of a `uint32_t`.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicStoreU32Rel(
    /* NOLINTNEXTLINE(readability-non-const-parameter) */
    volatile uint32_t *pVal,
    uint32_t           val
)
{
    __atomic_store_n(pVal, val, __ATOMIC_RELEASE);
}

/**
 * @brief Atomic acquire-release bitwise OR on a `uint32_t`; returns previous
 *        value.
 * @since hal 2.1.0
 */
static inline uint32_t
embrHalAtomicFetchOrU32(
    /* NOLINTNEXTLINE(readability-non-const-parameter) */
    volatile uint32_t *pVal,
    uint32_t           bits
)
{
    return __atomic_fetch_or(pVal, bits, __ATOMIC_ACQ_REL);
}

/**
 * @brief Atomic acquire-release exchange of a `uint32_t`; returns previous
 *        value.
 * @since hal 2.1.0
 */
static inline uint32_t
embrHalAtomicExchangeU32(
    /* NOLINTNEXTLINE(readability-non-const-parameter) */
    volatile uint32_t *pVal,
    uint32_t           val
)
{
    return __atomic_exchange_n(pVal, val, __ATOMIC_ACQ_REL);
}

/**
 * @brief Acquire-ordered atomic load of a `bool`.
 * @since hal 2.1.0
 */
static inline bool
embrHalAtomicLoadBoolAcq(
    const volatile bool *pVal
)
{
    return __atomic_load_n(pVal, __ATOMIC_ACQUIRE);
}

/**
 * @brief Release-ordered atomic store of a `bool`.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicStoreBoolRel(
    /* NOLINTNEXTLINE(readability-non-const-parameter) */
    volatile bool *pVal,
    bool           val
)
{
    __atomic_store_n(pVal, val, __ATOMIC_RELEASE);
}

/**
 * @brief Acquire memory fence.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicFenceAcq(
    void
)
{
#if defined(__SANITIZE_THREAD__) && !defined(__clang__)
    __atomic_signal_fence(__ATOMIC_ACQUIRE);
#else
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
#endif
}

/**
 * @brief Release memory fence.
 * @since hal 2.1.0
 */
static inline void
embrHalAtomicFenceRel(
    void
)
{
#if defined(__SANITIZE_THREAD__) && !defined(__clang__)
    __atomic_signal_fence(__ATOMIC_RELEASE);
#else
    __atomic_thread_fence(__ATOMIC_RELEASE);
#endif
}

#endif

/**
 * @brief Tear-resistant volatile read of a 4-byte little-endian `uint32_t`
 *        updated infrequently from an ISR (such as USB CDC line-coding baud).
 *
 * Pair ISR writes with embrHalAtomicFenceRel() after storing the bytes.
 *
 * @since hal 2.1.0
 */
static inline uint32_t
embrHalAtomicReadU32Le(
    const uint8_t bytes[4]
)
{
    const volatile uint8_t *pSrc = bytes;
    uint32_t                prev = 0U;
    uint32_t                cur  = 0U;
    for (uint32_t attempt = 0U; attempt < 3U; ++attempt)
    {
        embrHalAtomicFenceAcq();
        cur = (uint32_t)pSrc[0] | ((uint32_t)pSrc[1] << 8U) |
              ((uint32_t)pSrc[2] << 16U) | ((uint32_t)pSrc[3] << 24U);
        if ((attempt > 0U) && (cur == prev))
        {
            break;
        }
        prev = cur;
    }
    return cur;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
