/**
 * @file stream.c
 * @brief `stream.h`, on every kernel. The count is under the lock; the bytes that it doesn't
 *        cover are the writer's, and those it does are the reader's.
 */

/* ==== Application Includes ================================================ */
#include "wait_list.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/stream.h>
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define LENGTH_BYTES 2U /**< Before each message, the lower one first. */

/* ==== Forward Declarations ================================================ */

static embrOsStatus_t s_awaitRoom(
    embrOsStream_t  *pStream,
    uint32_t         want,
    uint32_t        *pRoom,
    embrOsDeadline_t end
);
static embrOsStatus_t s_awaitBytes(
    embrOsStream_t *pStream,
    uint32_t        want,
    uint32_t       *pCount,
    uint32_t        timeoutMs
);
static embrOsStatus_t s_await(
    embrOsStream_t       *pStream,
    embrOsWaitListHead_t *pList,
    bool                  bRoom,
    uint32_t              want,
    uint32_t             *pHave,
    uint32_t              timeoutMs
);
static void
s_copyIn(embrOsStream_t *pStream, const uint8_t *pData, uint32_t len);
static void s_copyOut(embrOsStream_t *pStream, uint8_t *pData, uint32_t len);
static void s_changeCount(embrOsStream_t *pStream, uint32_t in, uint32_t out);
static embrOsWaitList_t *s_list(embrOsWaitListHead_t *pHead);
static bool              s_isReady(const embrOsStream_t *pStream);

/* ==== Function Implementations: Bytes ===================================== */

embrOsStatus_t
embrOsStreamInit
(
    embrOsStream_t *pStream,
    void           *pBuffer,
    size_t          size
)
{
    if (pStream == NULL || pBuffer == NULL || size == 0U || size > INT32_MAX)
    {
        return EMBR_OS_INVALID;
    }
    embrOsSpinLockInit(&pStream->lock);
    pStream->writer.pFirst = NULL;
    pStream->reader.pFirst = NULL;
    pStream->pBuffer       = (uint8_t *)pBuffer;
    pStream->size          = (uint32_t)size;
    pStream->count         = 0U;
    pStream->writeAt       = 0U;
    pStream->readAt        = 0U;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsStreamWrite
(
    embrOsStream_t *pStream,
    const void     *pData,
    uint32_t        len,
    uint32_t       *pSent,
    uint32_t        timeoutMs
)
{
    uint32_t       sent   = 0U;
    embrOsStatus_t status = EMBR_OS_OK;
    if (!s_isReady(pStream) || (pData == NULL && len != 0U))
    {
        status = EMBR_OS_INVALID;
    }
    else if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        status = EMBR_OS_CONTEXT;
    }
    else
    {
        const embrOsDeadline_t end = embrOsDeadlineIn(timeoutMs);
        while (sent < len && status == EMBR_OS_OK)
        {
            uint32_t room = 0U;
            status        = s_awaitRoom(pStream, 1U, &room, end);
            if (status == EMBR_OS_OK)
            {
                const uint32_t part = len - sent < room ? len - sent : room;
                s_copyIn(pStream, (const uint8_t *)pData + sent, part);
                s_changeCount(pStream, part, 0U);
                sent += part;
            }
        }
        status = status == EMBR_OS_EMPTY ? EMBR_OS_TIMEOUT : status;
    }
    if (pSent != NULL)
    {
        *pSent = sent;
    }
    return status;
}

embrOsStatus_t
embrOsStreamRead
(
    embrOsStream_t *pStream,
    void           *pData,
    uint32_t        max,
    uint32_t       *pGot,
    uint32_t        timeoutMs
)
{
    if (pGot == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pGot = 0U;
    if (!s_isReady(pStream) || pData == NULL || max == 0U)
    {
        return EMBR_OS_INVALID;
    }
    uint32_t             count  = 0U;
    const embrOsStatus_t status = s_awaitBytes(pStream, 1U, &count, timeoutMs);
    if (status != EMBR_OS_OK)
    {
        return status;
    }
    *pGot = count < max ? count : max;
    s_copyOut(pStream, (uint8_t *)pData, *pGot);
    s_changeCount(pStream, 0U, *pGot);
    return EMBR_OS_OK;
}

uint32_t
embrOsStreamCount
(
    embrOsStream_t *pStream
)
{
    if (!s_isReady(pStream))
    {
        return 0U;
    }
    const embrOsSpinState_t state = embrOsSpinLockTake(&pStream->lock);
    const uint32_t          count = pStream->count;
    embrOsSpinLockGive(&pStream->lock, state);
    return count;
}

/* ==== Function Implementations: Messages ================================== */

embrOsStatus_t
embrOsMessageSend
(
    embrOsStream_t *pStream,
    const void     *pData,
    uint32_t        len,
    uint32_t        timeoutMs
)
{
    if (!s_isReady(pStream) || (pData == NULL && len != 0U) ||
        len > UINT16_MAX || len + LENGTH_BYTES > pStream->size)
    {
        return EMBR_OS_INVALID;
    }
    if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    uint32_t             room   = 0U;
    const embrOsStatus_t status = s_awaitRoom(
        pStream, len + LENGTH_BYTES, &room, embrOsDeadlineIn(timeoutMs)
    );
    if (status != EMBR_OS_OK)
    {
        return status == EMBR_OS_EMPTY ? EMBR_OS_FULL : status;
    }
    const uint8_t length[LENGTH_BYTES] = {(uint8_t)(len & 0xFFU),
                                          (uint8_t)(len >> 8U)};
    s_copyIn(pStream, length, LENGTH_BYTES);
    s_copyIn(pStream, (const uint8_t *)pData, len);
    // Only now: the reader never sees a part of it.
    s_changeCount(pStream, len + LENGTH_BYTES, 0U);
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMessageReceive
(
    embrOsStream_t *pStream,
    void           *pData,
    uint32_t        max,
    uint32_t       *pLen,
    uint32_t        timeoutMs
)
{
    if (pLen == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pLen = 0U;
    if (!s_isReady(pStream) || (pData == NULL && max != 0U))
    {
        return EMBR_OS_INVALID;
    }
    uint32_t             count = 0U;
    const embrOsStatus_t status =
        s_awaitBytes(pStream, LENGTH_BYTES, &count, timeoutMs);
    if (status != EMBR_OS_OK)
    {
        return status;
    }
    const uint32_t before = pStream->readAt;
    uint8_t        length[LENGTH_BYTES];
    s_copyOut(pStream, length, LENGTH_BYTES);
    *pLen = (uint32_t)length[0] | ((uint32_t)length[1] << 8U);
    if (*pLen > max)
    {
        pStream->readAt = before;
        return EMBR_OS_NO_MEMORY;
    }
    s_copyOut(pStream, (uint8_t *)pData, *pLen);
    s_changeCount(pStream, 0U, *pLen + LENGTH_BYTES);
    return EMBR_OS_OK;
}

/* ==== Static Function Implementations ===================================== */

static embrOsStatus_t
s_awaitRoom
(
    embrOsStream_t  *pStream,
    uint32_t         want,
    uint32_t        *pRoom,
    embrOsDeadline_t end
)
{
    return s_await(
        pStream, &pStream->writer, true, want, pRoom, embrOsDeadlineLeft(end)
    );
}

static embrOsStatus_t
s_awaitBytes
(
    embrOsStream_t *pStream,
    uint32_t        want,
    uint32_t       *pCount,
    uint32_t        timeoutMs
)
{
    return s_await(pStream, &pStream->reader, false, want, pCount, timeoutMs);
}

/** @brief Waits for @p want bytes, of room or in it; #EMBR_OS_EMPTY if it wasn't to wait. */
static embrOsStatus_t
s_await
(
    embrOsStream_t       *pStream,
    embrOsWaitListHead_t *pList,
    bool                  bRoom,
    uint32_t              want,
    uint32_t             *pHave,
    uint32_t              timeoutMs
)
{
    if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    const embrOsTaskRef_t   self   = embrOsTaskSelf();
    embrOsWaiter_t          waiter = {.task     = self,
                                      .priority = embrOsTaskPriority(self),
                                      .pData    = pHave,
                                      .want     = want};
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pStream->lock);
    *pHave = bRoom ? pStream->size - pStream->count : pStream->count;
    if (*pHave >= want)
    {
        embrOsSpinLockGive(&pStream->lock, state);
        return EMBR_OS_OK;
    }
    if (timeoutMs == EMBR_OS_NO_WAIT)
    {
        embrOsSpinLockGive(&pStream->lock, state);
        return EMBR_OS_EMPTY;
    }
    embrOsWaitListAdd(s_list(pList), &waiter);
    return embrOsWaitListAwait(
        s_list(pList), &waiter, &pStream->lock, state, timeoutMs
    );
}

static void
s_copyIn
(
    embrOsStream_t *pStream,
    const uint8_t  *pData,
    uint32_t        len
)
{
    const uint32_t toEnd = pStream->size - pStream->writeAt;
    const uint32_t first = len < toEnd ? len : toEnd;
    if (first != 0U)
    {
        (void)memcpy(&pStream->pBuffer[pStream->writeAt], pData, first);
    }
    if (len > first)
    {
        (void)memcpy(pStream->pBuffer, pData + first, len - first);
    }
    pStream->writeAt = (pStream->writeAt + len) % pStream->size;
}

static void
s_copyOut
(
    embrOsStream_t *pStream,
    uint8_t        *pData,
    uint32_t        len
)
{
    const uint32_t toEnd = pStream->size - pStream->readAt;
    const uint32_t first = len < toEnd ? len : toEnd;
    if (first != 0U)
    {
        (void)memcpy(pData, &pStream->pBuffer[pStream->readAt], first);
    }
    if (len > first)
    {
        (void)memcpy(pData + first, pStream->pBuffer, len - first);
    }
    pStream->readAt = (pStream->readAt + len) % pStream->size;
}

/** @brief Hands bytes over, and wakes the other side if it has what it waits for. */
static void
s_changeCount
(
    embrOsStream_t *pStream,
    uint32_t        in,
    uint32_t        out
)
{
    bool              bWoken = false;
    embrOsWaitList_t *pList =
        s_list(in != 0U ? &pStream->reader : &pStream->writer);
    const embrOsSpinState_t state = embrOsSpinLockTake(&pStream->lock);
    pStream->count                = (pStream->count + in) - out;
    const uint32_t have =
        in != 0U ? pStream->count : pStream->size - pStream->count;
    if (pList->pFirst != NULL && have >= pList->pFirst->want)
    {
        *(uint32_t *)pList->pFirst->pData = have;
        bWoken = embrOsWaitListServe(pList, pList->pFirst);
    }
    embrOsSpinLockGive(&pStream->lock, state);
    embrOsPortYield(bWoken);
}

static embrOsWaitList_t *
s_list
(
    embrOsWaitListHead_t *pHead
)
{
    return (embrOsWaitList_t *)(void *)pHead;
}

static bool
s_isReady
(
    const embrOsStream_t *pStream
)
{
    return pStream != NULL && pStream->pBuffer != NULL;
}
