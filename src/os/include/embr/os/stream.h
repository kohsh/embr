/**
 * @file stream.h
 * @brief Bytes, or messages of any length, from one writer to one reader.
 *
 * Copying is done with interrupts on. For that there may only be one that writes and one that
 * reads at a time, tasks or interrupts.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>
#include <embr/os/wait.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief A stream. Zeroed or static memory is one that isn't set up. @since os 2.0.0 */
typedef struct embrOsStream
{
    embrOsSpinLock_t     lock;
    embrOsWaitListHead_t writer;
    embrOsWaitListHead_t reader;
    uint8_t             *pBuffer; /**< NULL when it isn't set up. */
    uint32_t             size;
    uint32_t             count;   /**< Bytes in it. Under the lock. */
    uint32_t             writeAt; /**< The writer's own. */
    uint32_t             readAt;  /**< The reader's own. */
} embrOsStream_t;

/* ==== Public Function Declarations: Bytes ================================= */

/**
 * @brief Sets a stream up, empty. Before anybody uses it.
 * @param pStream Its memory.
 * @param pBuffer Memory for the bytes, as long as @p pStream.
 * @param size    How many fit.
 * @since os 2.0.0
 */
embrOsStatus_t
embrOsStreamInit(embrOsStream_t *pStream, void *pBuffer, size_t size);

/**
 * @brief Writes @p len bytes, as room comes. From a task; with #EMBR_OS_NO_WAIT from anywhere.
 * @param pStream   The stream.
 * @param pData     The bytes; more than fit at once is fine.
 * @param len       How many.
 * @param pSent     How many it has written, also if it wasn't all. May be NULL.
 * @param timeoutMs The longest wait for all of them.
 * @return #EMBR_OS_OK for all; else #EMBR_OS_TIMEOUT, or #EMBR_OS_DELETED if the task is
 *         asked to stop meanwhile.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsStreamWrite(
    embrOsStream_t *pStream,
    const void     *pData,
    uint32_t        len,
    uint32_t       *pSent,
    uint32_t        timeoutMs
);

/**
 * @brief Reads what is there, and waits for the first byte. From a task; with
 *        #EMBR_OS_NO_WAIT from anywhere.
 * @param pStream   The stream.
 * @param pData     Where to.
 * @param max       How many fit there.
 * @param pGot      How many came. Not NULL.
 * @param timeoutMs The longest wait.
 * @return #EMBR_OS_EMPTY if there was none and it wasn't to wait, #EMBR_OS_TIMEOUT if none
 *         came in time, #EMBR_OS_DELETED if the task is asked to stop meanwhile.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsStreamRead(
    embrOsStream_t *pStream,
    void           *pData,
    uint32_t        max,
    uint32_t       *pGot,
    uint32_t        timeoutMs
);

/** @brief How many bytes are in it. From anywhere. @since os 2.0.0 */
uint32_t embrOsStreamCount(embrOsStream_t *pStream);

/* ==== Public Function Declarations: Messages ============================== */

/**
 * @brief Writes one message, all of it or nothing. It takes two bytes more than it has. Not
 *        with embrOsStreamWrite() on the same stream.
 * @return #EMBR_OS_INVALID if it can never fit; #EMBR_OS_FULL if it doesn't now and it wasn't
 *         to wait; #EMBR_OS_TIMEOUT; #EMBR_OS_DELETED.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsMessageSend(
    embrOsStream_t *pStream,
    const void     *pData,
    uint32_t        len,
    uint32_t        timeoutMs
);

/**
 * @brief Reads one message.
 * @param pStream   The stream.
 * @param pData     Where to.
 * @param max       How many bytes fit there.
 * @param pLen      How long it is. Not NULL.
 * @param timeoutMs The longest wait.
 * @return #EMBR_OS_NO_MEMORY if it is longer than @p max: it stays, and @p pLen says how long
 *         it is. Else as embrOsStreamRead().
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsMessageReceive(
    embrOsStream_t *pStream,
    void           *pData,
    uint32_t        max,
    uint32_t       *pLen,
    uint32_t        timeoutMs
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
