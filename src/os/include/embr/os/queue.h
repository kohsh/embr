/**
 * @file queue.h
 * @brief Items of one size, handed from anybody to tasks, in order.
 *
 * Items are copied, in and out, with interrupts off: send a pointer to what is bigger than
 * some dozen bytes.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>
#include <embr/os/wait.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief A queue. Zeroed or static memory is one that isn't set up. @since os 2.0.0 */
typedef struct embrOsQueueObj
{
    embrOsSpinLock_t     lock;
    embrOsWaitListHead_t senders;
    embrOsWaitListHead_t receivers;
    uint8_t             *pItems; /**< NULL when it isn't set up. */
    uint32_t             itemSize;
    uint32_t             capacity;
    uint32_t             first;
    uint32_t             count;
} embrOsQueueObj_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Sets a queue up, empty. Before anybody uses it.
 * @param pQueue   Its memory.
 * @param pItems   Memory for @p capacity items, as long as @p pQueue.
 * @param itemSize Bytes in one.
 * @param capacity How many.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsQueueInit(
    embrOsQueueObj_t *pQueue,
    void             *pItems,
    size_t            itemSize,
    uint32_t          capacity
);

/**
 * @brief Puts a copy of @p pItem at the end. From a task; with #EMBR_OS_NO_WAIT from anywhere.
 * @return #EMBR_OS_FULL if there was no room and it wasn't to wait, #EMBR_OS_TIMEOUT if there
 *         was none in time, #EMBR_OS_DELETED if the task is asked to stop meanwhile.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsQueueSend(
    embrOsQueueObj_t *pQueue,
    const void       *pItem,
    uint32_t          timeoutMs
);

/** @brief embrOsQueueSend(), but it is received next. @since os 2.0.0 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsQueueSendFirst(
    embrOsQueueObj_t *pQueue,
    const void       *pItem,
    uint32_t          timeoutMs
);

/**
 * @brief For a queue of one item, the latest value of something: replaces it. Never waits.
 *        From anywhere.
 * @return #EMBR_OS_INVALID if the queue has room for more.
 * @since os 2.0.0
 */
embrOsStatus_t
embrOsQueueOverwrite(embrOsQueueObj_t *pQueue, const void *pItem);

/**
 * @brief Takes the first item. From a task; with #EMBR_OS_NO_WAIT from anywhere.
 * @return #EMBR_OS_EMPTY if there was none and it wasn't to wait, #EMBR_OS_TIMEOUT if none
 *         came in time, #EMBR_OS_DELETED if the task is asked to stop meanwhile.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsQueueReceive(embrOsQueueObj_t *pQueue, void *pItem, uint32_t timeoutMs);

/** @brief Copies the first item and leaves it there; #EMBR_OS_EMPTY if there is none. From
 *  anywhere. @since os 2.0.0 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsQueuePeek(embrOsQueueObj_t *pQueue, void *pItem);

/** @brief How many items are in it. From anywhere. @since os 2.0.0 */
uint32_t embrOsQueueCount(embrOsQueueObj_t *pQueue);

/** @brief How many more fit. From anywhere. @since os 2.0.0 */
uint32_t embrOsQueueRoom(embrOsQueueObj_t *pQueue);

/** @brief Drops all items; those that wait to send get their turn. From anywhere. @since os 2.0.0 */
embrOsStatus_t embrOsQueueReset(embrOsQueueObj_t *pQueue);

/* ==== Macros ============================================================== */

/**
 * @brief Defines a queue type that only takes one type of item, with its memory inside:
 *        `name_t`, `nameInit()`, `nameSend()` and `nameReceive()`.
 *
 * @code
 * EMBR_OS_QUEUE_TYPE(readings, reading_t, 8)
 * static readings_t s_readings;
 * readingsInit(&s_readings);
 * embrOsStatus_t status = readingsSend(&s_readings, &reading, 10U);
 * @endcode
 *
 * The other calls take its member `queue`.
 * @since os 2.0.0
 */
#define EMBR_OS_QUEUE_TYPE(name, type, slots)                                  \
    typedef struct name                                                        \
    {                                                                          \
        embrOsQueueObj_t queue;                                                \
        type             items[slots];                                         \
    } name##_t;                                                                \
    static inline embrOsStatus_t name##Init(name##_t *pQueue)                  \
    {                                                                          \
        return embrOsQueueInit(                                                \
            &pQueue->queue, pQueue->items, sizeof(type), (slots)               \
        );                                                                     \
    }                                                                          \
    EMBR_OS_MUST_CHECK static inline embrOsStatus_t name##Send(                \
        name##_t *pQueue, const type *pItem, uint32_t timeoutMs                \
    )                                                                          \
    {                                                                          \
        return embrOsQueueSend(&pQueue->queue, pItem, timeoutMs);              \
    }                                                                          \
    EMBR_OS_MUST_CHECK static inline embrOsStatus_t name##Receive(             \
        name##_t *pQueue, type *pItem, uint32_t timeoutMs                      \
    )                                                                          \
    {                                                                          \
        return embrOsQueueReceive(&pQueue->queue, pItem, timeoutMs);           \
    }

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
