/**
 * @file waiter.h
 * @brief OS-aware sleeping wait on top of HAL async transfers.
 *
 * Lets a task start a DMA transfer and sleep on a binary semaphore until the
 * HAL's completion interrupt fires, freeing the CPU for other tasks. On a
 * timeout, the transfer is cancelled and any late completion is drained so it
 * cannot wake the next wait.
 *
 * @defgroup embr_os_hal HAL-OS Bridge (C11)
 * @brief Bridges between `embr::hal` and `embr::os`: per-object locks and
 *        OS-aware sleeping waits on async HAL transfers.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/adc.h>
#include <embr/hal/i2c.h>
#include <embr/hal/spi.h>
#include <embr/hal/status.h>
#include <embr/hal/uart.h>
#include <embr/os/legacy.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Context that wakes a sleeping task from a HAL completion interrupt.
 *
 * Bind `doneCb = embrOsHalWaiterDone` and `pDoneCtx = &waiter` in the
 * peripheral's config. One waiter serves one peripheral at a time.
 *
 * @since os_hal 1.0.0
 */
typedef struct embrOsHalWaiter
{
    /** Bound OS interface. */
    embrOs_t os;
    /** Binary semaphore given from ISR and taken by the waiting task. */
    embrOsSem_t *pSem;
    /** Completion status stored atomically by embrOsHalWaiterDone(). */
    volatile uint32_t status;
} embrOsHalWaiter_t;

/**
 * @brief The same for a UART, where one task may send while another receives.
 * Bind `txDoneCb = embrOsHalUartSent`, `rxReadyCb = embrOsHalUartReady` and
 * `pCbCtx = &waiter` in the UART's config.
 * @since os_hal 1.0.0
 */
typedef struct embrOsHalUartWaiter
{
    embrOsHalWaiter_t tx; /**< Whoever waits until its bytes are sent. */
    embrOsHalWaiter_t rx; /**< Whoever waits for bytes. */
} embrOsHalUartWaiter_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes @p pWaiter with a fresh binary semaphore from @p os.
 *        From a task only.
 * @return False if @p pWaiter is NULL or the OS could not allocate a semaphore.
 * @since os_hal 1.0.0
 */
bool embrOsHalWaiterInit(embrOsHalWaiter_t *pWaiter, embrOs_t os);

/**
 * @brief Completion callback matching #embrHalSpiDoneFn_t and #embrHalI2cDoneFn_t: stores @p status and
 *        gives the waiter's semaphore from the interrupt. ISR context.
 * @since os_hal 1.0.0
 */
void embrOsHalWaiterDone(void *pCtx, embrHalStatus_t status);

/**
 * @brief Sleeps up to @p timeoutMs for embrOsHalWaiterDone() to fire.
 *        From a task only.
 * @return The status reported by embrOsHalWaiterDone(), #EMBR_HAL_TIMEOUT if
 *         the wait expired, or #EMBR_HAL_INVALID if @p pWaiter is invalid.
 * @since os_hal 1.0.0
 */
embrHalStatus_t
embrOsHalWaiterWait(embrOsHalWaiter_t *pWaiter, uint32_t timeoutMs);

/**
 * @brief Starts a full-duplex SPI DMA transfer on @p pSpi and sleeps on
 *        @p pWaiter until completion or @p timeoutMs. From a task only.
 *
 * @p pSpi must have been created with `doneCb = embrOsHalWaiterDone` and
 * `pDoneCtx = pWaiter`. On timeout, cancels the transfer via
 * embrHalSpiCancel() and drains any late semaphore signal so it cannot wake a
 * subsequent wait.
 *
 * @return #EMBR_HAL_OK, #EMBR_HAL_TIMEOUT, #EMBR_HAL_BUSY,
 *         #EMBR_HAL_UNSUPPORTED, #EMBR_HAL_ERROR, or #EMBR_HAL_INVALID.
 * @since os_hal 1.0.0
 */
embrHalStatus_t embrOsHalSpiTransfer(
    embrOsHalWaiter_t  *pWaiter,
    const embrHalSpi_t *pSpi,
    const uint8_t      *pTx,
    uint8_t            *pRx,
    uint32_t            len,
    uint32_t            timeoutMs
);

/**
 * @brief embrHalI2cTransfer() that sleeps on @p pWaiter meanwhile. From a task only.
 *
 * @p pI2c must have been created with `doneCb = embrOsHalWaiterDone` and
 * `pDoneCtx = pWaiter`. On timeout the transfer is cancelled.
 *
 * @return What embrHalI2cTransfer() returns.
 * @since os_hal 1.0.0
 */
embrHalStatus_t embrOsHalI2cTransfer(
    embrOsHalWaiter_t  *pWaiter,
    const embrHalI2c_t *pI2c,
    uint8_t             address7,
    const uint8_t      *pTx,
    uint16_t            txLen,
    uint8_t            *pRx,
    uint16_t            rxLen,
    uint32_t            timeoutMs
);

/**
 * @brief embrHalAdcStart() and a sleep on @p pWaiter until its values are there. From a
 *        task only.
 * @p pAdc must have been created with `doneCb = embrOsHalWaiterDone` and
 * `pDoneCtx = pWaiter`. On timeout the batch is cancelled.
 * @return What embrHalAdcStart() returns, or how the batch ended.
 * @since os_hal 1.0.0
 */
embrHalStatus_t embrOsHalAdcScans(
    embrOsHalWaiter_t  *pWaiter,
    const embrHalAdc_t *pAdc,
    uint16_t           *pValues,
    uint32_t            scans,
    uint32_t            timeoutMs
);

/**
 * @brief Readies @p pWaiter with two binary semaphores from @p os. From a task only.
 * @return False if @p pWaiter is NULL or there is no memory for them.
 * @since os_hal 1.0.0
 */
bool embrOsHalUartWaiterInit(embrOsHalUartWaiter_t *pWaiter, embrOs_t os);

/** @brief The UART's `txDoneCb`. ISR context. @since os_hal 1.0.0 */
void embrOsHalUartSent(void *pCtx, embrHalStatus_t status);

/** @brief The UART's `rxReadyCb`. ISR context. @since os_hal 1.0.0 */
void embrOsHalUartReady(void *pCtx);

/**
 * @brief embrHalUartStartTransmit() and a sleep until the last byte has left @p pData.
 *        From one task at a time. On timeout the rest isn't sent.
 * @return What embrHalUartStartTransmit() returns, or how it ended.
 * @since os_hal 1.0.0
 */
embrHalStatus_t embrOsHalUartTransmit(
    embrOsHalUartWaiter_t *pWaiter,
    const embrHalUart_t   *pUart,
    const uint8_t         *pData,
    uint16_t               len,
    uint32_t               timeoutMs
);

/**
 * @brief Sleeps until bytes have come, after embrHalUartStartReceive(). From one task
 *        at a time.
 * @return How many of at most @p max are in @p pOut: 0 only after @p timeoutMs.
 * @since os_hal 1.0.0
 */
uint16_t embrOsHalUartReceive(
    embrOsHalUartWaiter_t *pWaiter,
    const embrHalUart_t   *pUart,
    uint8_t               *pOut,
    uint16_t               max,
    uint32_t               timeoutMs
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os_hal */
