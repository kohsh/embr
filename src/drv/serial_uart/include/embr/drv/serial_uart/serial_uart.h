/**
 * @file serial_uart.h
 * @brief Portable lock-free SPSC ring-buffer RX and interrupt-driven TX UART
 *        driver.
 *
 * Operates strictly on a caller-owned `embrDrvSerialUartDev_t` instance passed by
 * pointer and accesses UART registers via @ref embr_hal and OS primitives
 * via @ref embr_os.
 *
 * @defgroup embr_drv_serial_uart Driver: Serial over UART (C11)
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/uart.h>
#include <embr/os/mutex.h>
#include <embr/os/semaphore.h>
#include <embr/os/task.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief RX ring-buffer capacity in bytes (must be a power of two).
 * @since drv_serial_uart 1.0.0
 */
#define EMBR_DRV_SERIAL_UART_RX_RING_SIZE (2048U)

/** @brief TX staging buffer capacity in bytes. @since drv_serial_uart 1.0.0 */
#define EMBR_DRV_SERIAL_UART_TX_BUF_SIZE (320U)

/* ==== Types =============================================================== */

/**
 * @brief Configuration passed to `embrDrvSerialUartInit()`.
 * @since drv_serial_uart 1.0.0
 */
typedef struct embrDrvSerialUartConfig
{
    /** @brief Hardware UART config (used when `uart.pOps == NULL`). */
    const embrHalUartConfig_t *pUartCfg;
    /** @brief Optional pre-bound UART interface (for host mocks). */
    embrHalUart_t uart;
    /** @brief The task to signal when there is something to read; NULL for none. */
    embrOsTaskRef_t rxTask;
    /** @brief The signal it gets, for embrOsTaskWaitSignal(). */
    uint32_t rxSignal;
    /** @brief Delimiter byte triggering immediate RX task notification. */
    uint8_t rxWakeByte;
} embrDrvSerialUartConfig_t;

/**
 * @brief Per-instance UART serial device owning its UART HAL object.
 * @since drv_serial_uart 1.0.0
 */
typedef struct embrDrvSerialUartDev
{
    /** @brief Owned UART HAL object. */
    embrHalUartObj_t  uart;
    embrOsSemaphore_t txDone;
    embrOsMutexObj_t  txMutex;
    embrOsSpinLock_t  rxLock; /**< Around the next two. */
    embrOsTaskRef_t   rxTask;
    uint32_t          rxSignal;
    uint8_t           rxWakeByte;

    uint8_t           rxRing[EMBR_DRV_SERIAL_UART_RX_RING_SIZE];
    volatile uint32_t rxHead;
    volatile uint32_t rxTail;

    uint8_t           txBuf[EMBR_DRV_SERIAL_UART_TX_BUF_SIZE];
    volatile uint32_t txPos;
    volatile uint32_t txLen;
    bool              bInitialized;
} embrDrvSerialUartDev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes a UART serial device instance and enables hardware RX
 *        interrupts.
 * @param pDev UART device instance pointer.
 * @param pCfg The UART, and whom to tell of received bytes.
 * @return true on success.
 * @since drv_serial_uart 1.0.0
 */
bool embrDrvSerialUartInit(
    embrDrvSerialUartDev_t          *pDev,
    const embrDrvSerialUartConfig_t *pCfg
);

/**
 * @brief Names the task that is signalled @p rxSignal when RX data arrives, or none.
 *        From anywhere.
 * @since drv_serial_uart 1.0.0
 */
void embrDrvSerialUartSetRxTask(
    embrDrvSerialUartDev_t *pDev,
    embrOsTaskRef_t         rxTask,
    uint32_t                rxSignal
);

/**
 * @brief Reads up to @p maxLen bytes from the lock-free RX ring buffer.
 * @return Number of bytes copied into @p pDst.
 * @since drv_serial_uart 1.0.0
 */
size_t embrDrvSerialUartRead(
    embrDrvSerialUartDev_t *pDev,
    uint8_t                *pDst,
    size_t                  maxLen
);

/**
 * @brief Transmits a complete buffer over UART (interrupt-driven when scheduler
 *        is running, polling otherwise).
 * @return true if the entire buffer was transmitted.
 * @since drv_serial_uart 1.0.0
 */
bool embrDrvSerialUartWrite(
    embrDrvSerialUartDev_t *pDev,
    const uint8_t          *pData,
    size_t                  len
);

/**
 * @brief Transmits a NUL-terminated debug log string over UART in chunks
 *        (thread-safe).
 * @since drv_serial_uart 1.0.0
 */
void embrDrvSerialUartWriteStr(embrDrvSerialUartDev_t *pDev, const char *pStr);

/**
 * @brief Transmits a NUL-terminated string using blocking polling TX (safe in
 *        fatal fault handlers).
 * @since drv_serial_uart 1.0.0
 */
void embrDrvSerialUartWritePollingStr(
    embrDrvSerialUartDev_t *pDev,
    const char             *pStr
);

/**
 * @brief ISR hook invoked by the UART HAL when one RX byte has been received.
 * @since drv_serial_uart 1.0.0
 */
void embrDrvSerialUartOnRxByteIsr(embrDrvSerialUartDev_t *pDev, uint8_t byte);

/**
 * @brief ISR hook invoked by the UART HAL when the TX data register is empty
 *        (TXE).
 * @since drv_serial_uart 1.0.0
 */
void embrDrvSerialUartOnTxEmptyIsr(embrDrvSerialUartDev_t *pDev);

/**
 * @brief Dispatches the owned UART hardware interrupt for @p pDev.
 * @since drv_serial_uart 1.0.0
 */
void embrDrvSerialUartIrqHandler(embrDrvSerialUartDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_serial_uart */
