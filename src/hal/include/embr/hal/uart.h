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
#include <embr/hal/status.h>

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
#define EMBR_HAL_UART_STORAGE_SIZE (512U)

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

/**
 * @brief ISR callback when embrHalUartStartTransmit() finishes moving its last
 *        byte out of memory (or fails).
 *
 * Runs in interrupt context. May call embrHalUartStartTransmit() to queue the
 * next buffer. Must not call embrHalUartTransmit(),
 * embrHalUartCancelTransmit(), or embrHalUartStopReceive().
 *
 * @since hal 3.0.0
 */
typedef void (*embrHalUartDoneFn_t)(void *pCtx, embrHalStatus_t status);

/**
 * @brief ISR callback when buffered RX has data after a pause or the ring is
 *        at least half full.
 *
 * Runs in interrupt context. May call embrHalUartTakeOverrun() or wake a task.
 * Must not call embrHalUartStopReceive() or blocking functions.
 *
 * @since hal 3.0.0
 */
typedef void (*embrHalUartRxReadyFn_t)(void *pCtx);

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
    /** @since hal 3.0.0 */
    embrHalStatus_t (*startTransmit)(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len
    );
    /** @since hal 3.0.0 */
    void (*cancelTransmit)(void *pCtx);
    /** @since hal 3.0.0 */
    embrHalStatus_t (*startReceive)(
        void    *pCtx,
        uint8_t *pRing,
        uint16_t ringBytes
    );
    /** @since hal 3.0.0 */
    uint16_t (*receive)(void *pCtx, uint8_t *pOut, uint16_t max);
    /** @since hal 3.0.0 */
    bool (*takeOverrun)(void *pCtx);
    /** @since hal 3.0.0 */
    void (*stopReceive)(void *pCtx);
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
    /** Optional completion callback for embrHalUartStartTransmit(). @since hal 3.0.0 */
    embrHalUartDoneFn_t txDoneCb;
    /** Optional notification when RX ring has data after a pause or is half full. @since hal 3.0.0 */
    embrHalUartRxReadyFn_t rxReadyCb;
    /** Backend-specific settings, e.g. `embrHalStm32UartDma_t` on STM32. @since hal 3.0.0 */
    const void *pBackend;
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
 * @brief Dispatches the UART TX DMA stream interrupt for @p pObj (STM32).
 * @since hal 3.0.0
 */
void embrHalUartDmaTxIrqHandler(embrHalUartObj_t *pObj);

/**
 * @brief Dispatches the UART RX DMA stream interrupt for @p pObj (STM32).
 * @since hal 3.0.0
 */
void embrHalUartDmaRxIrqHandler(embrHalUartObj_t *pObj);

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

/**
 * @brief Starts sending @p len bytes from @p pData using DMA where available;
 *        `txDoneCb` runs from the interrupt once the last byte is out of
 *        memory. @p pData must remain valid until then. May be called from a
 *        task or from `txDoneCb` (interrupt).
 * @return #EMBR_HAL_BUSY if a transmit is already in flight.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalUartStartTransmit(
    const embrHalUart_t *pUart,
    const uint8_t       *pData,
    uint16_t             len
)
{
    if (pUart == NULL || pUart->pOps == NULL || pData == NULL || len == 0U)
    {
        return EMBR_HAL_INVALID;
    }
    if (pUart->pOps->startTransmit == NULL)
    {
        return EMBR_HAL_UNSUPPORTED;
    }
    return pUart->pOps->startTransmit(pUart->pCtx, pData, len);
}

/**
 * @brief Cancels an in-flight embrHalUartStartTransmit(). After this returns,
 *        `txDoneCb` will not run again from any core. From a task only.
 * @since hal 3.0.0
 */
static inline void
embrHalUartCancelTransmit(
    const embrHalUart_t *pUart
)
{
    if (pUart == NULL || pUart->pOps == NULL ||
        pUart->pOps->cancelTransmit == NULL ||
        !EMBR_HAL_LOCK_TAKE(pUart, EMBR_HAL_WAIT_FOREVER))
    {
        return;
    }
    pUart->pOps->cancelTransmit(pUart->pCtx);
    EMBR_HAL_LOCK_GIVE(pUart);
}

/**
 * @brief Starts continuous buffered receive into caller-owned @p pRing
 *        (@p ringBytes >= 2) without a per-byte interrupt. From a task only.
 * @return #EMBR_HAL_BUSY if buffered receive is already running.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalUartStartReceive(
    const embrHalUart_t *pUart,
    uint8_t             *pRing,
    uint16_t             ringBytes
)
{
    if (pUart == NULL || pUart->pOps == NULL || pRing == NULL || ringBytes < 2U)
    {
        return EMBR_HAL_INVALID;
    }
    if (pUart->pOps->startReceive == NULL)
    {
        return EMBR_HAL_UNSUPPORTED;
    }
    if (!EMBR_HAL_LOCK_TAKE(pUart, 0U))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pUart->pOps->startReceive(pUart->pCtx, pRing, ringBytes);
    EMBR_HAL_LOCK_GIVE(pUart);
    return status;
}

/**
 * @brief Copies up to @p max available bytes into @p pOut without blocking.
 *        After an overrun, oldest unread bytes were overwritten and the newest
 *        intact bytes in the ring are returned. Safe from a task or interrupt.
 * @since hal 3.0.0
 */
static inline uint16_t
embrHalUartReceive(
    const embrHalUart_t *pUart,
    uint8_t             *pOut,
    uint16_t             max
)
{
    if (pUart == NULL || pUart->pOps == NULL || pUart->pOps->receive == NULL ||
        pOut == NULL || max == 0U)
    {
        return 0U;
    }
    // No lock: a task that sends for seconds must not keep another from receiving.
    return pUart->pOps->receive(pUart->pCtx, pOut, max);
}

/**
 * @brief Returns true once if any received bytes were lost due to ring or
 *        hardware FIFO overrun since the previous call, then clears the flag.
 *        Safe from a task or interrupt.
 * @since hal 3.0.0
 */
static inline bool
embrHalUartTakeOverrun(
    const embrHalUart_t *pUart
)
{
    if (pUart == NULL || pUart->pOps == NULL ||
        pUart->pOps->takeOverrun == NULL)
    {
        return false;
    }
    return pUart->pOps->takeOverrun(pUart->pCtx);
}

/**
 * @brief Stops buffered receive started by embrHalUartStartReceive(). After
 *        this returns, `rxReadyCb` will not run again from any core. From a
 *        task only.
 * @since hal 3.0.0
 */
static inline void
embrHalUartStopReceive(
    const embrHalUart_t *pUart
)
{
    if (pUart == NULL || pUart->pOps == NULL ||
        pUart->pOps->stopReceive == NULL ||
        !EMBR_HAL_LOCK_TAKE(pUart, EMBR_HAL_WAIT_FOREVER))
    {
        return;
    }
    pUart->pOps->stopReceive(pUart->pCtx);
    EMBR_HAL_LOCK_GIVE(pUart);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
