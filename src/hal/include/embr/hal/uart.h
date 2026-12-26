/**
 * @file uart.h
 * @brief Portable UART byte-stream HAL interface and opaque factory
 *        declaration.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>
#include <embr/hal/pin.h>

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform UART instance.
 * @since hal 1.0.0
 */
#define EMBR_HAL_UART_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/**
 * @brief ISR callback signature for received UART byte events.
 * @since hal 1.0.0
 */
typedef void (*embrHalUartRxByteFn_t)(void *pCtx, uint8_t byte);

/**
 * @brief ISR callback signature for UART TX-empty (TXE) events.
 * @since hal 1.0.0
 */
typedef void (*embrHalUartTxEmptyFn_t)(void *pCtx);

/** @brief Operations table for a hardware UART peripheral. @since hal 1.0.0 */
typedef struct embrHalUartOps
{
    bool (*enableRxIrq)(void *pCtx);
    void (*setTxIrq)(void *pCtx, bool bEnable);
    bool (*transmitBlocking)(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    );
    void (*writeByteIsr)(void *pCtx, uint8_t byte);
} embrHalUartOps_t;

/**
 * @brief Bound UART peripheral interface (vtable + backend context).
 * @since hal 1.0.0
 */
typedef struct embrHalUart
{
    /** Operations vtable. */
    const embrHalUartOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
    EMBR_HAL_LOCK_MEMBER
} embrHalUart_t;

/**
 * @brief Caller-owned concrete UART HAL object
 *        (interface + opaque storage).
 * @since hal 1.0.0
 */
typedef struct embrHalUartObj
{
    /** Bound polymorphic interface. */
    embrHalUart_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_UART_STORAGE_SIZE];
    EMBR_HAL_LOCK_STORAGE
} embrHalUartObj_t;

/** @brief Portable UART instance identifiers. @since hal 1.0.0 */
typedef enum embrHalUartId
{
    EMBR_HAL_UART_1 = 0U,
    EMBR_HAL_UART_2,
    EMBR_HAL_UART_6,
    /** UART0 controller (e.g. RP2350 / ESP-IDF UART0). @since hal 2.0.0 */
    EMBR_HAL_UART_0,
} embrHalUartId_t;

/**
 * @brief Platform-neutral configuration for a hardware UART peripheral.
 * @since hal 1.0.0
 */
typedef struct embrHalUartConfig
{
    embrHalUartId_t uart;
    uint32_t        baudrate;
    embrHalPin_t    pinTx;
    embrHalPin_t    pinRx;
    /** 0 (most urgent) to 15. */
    uint32_t               irqPrio;
    embrHalUartRxByteFn_t  rxByteCb;
    embrHalUartTxEmptyFn_t txEmptyCb;
    void                  *pCbCtx;
} embrHalUartConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`.
 * @since hal 1.0.0
 */
bool embrHalUartCreate(embrHalUartObj_t *pObj, const embrHalUartConfig_t *pCfg);

/**
 * @brief Dispatches UART RX/error/TX interrupts for @p pObj.
 * @since hal 1.0.0
 */
void embrHalUartIrqHandler(embrHalUartObj_t *pObj);

/**
 * @brief Sends @p len bytes and waits for them. From a task only.
 * @return False if they weren't out after @p timeoutMs.
 * @since hal 3.0.0
 */
static inline bool
embrHalUartTransmit(
    const embrHalUart_t *pUart,
    const uint8_t       *pData,
    uint16_t             len,
    uint32_t             timeoutMs
)
{
    if (pUart == NULL || pUart->pOps == NULL ||
        pUart->pOps->transmitBlocking == NULL ||
        !EMBR_HAL_LOCK_TAKE(pUart, timeoutMs))
    {
        return false;
    }
    const bool bOk =
        pUart->pOps->transmitBlocking(pUart->pCtx, pData, len, timeoutMs);
    EMBR_HAL_LOCK_GIVE(pUart);
    return bOk;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
