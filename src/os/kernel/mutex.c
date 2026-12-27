/**
 * @file mutex.c
 * @brief `mutex.h`'s mutex on FreeRTOS and ESP-IDF.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>

/* ==== System Includes ===================================================== */
#if defined(ESP_PLATFORM)
#include <freertos/semphr.h>
#else
#include <semphr.h>
#endif

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

#if INCLUDE_xSemaphoreGetMutexHolder != 1
#error "embr::os needs INCLUDE_xSemaphoreGetMutexHolder 1 in FreeRTOSConfig.h"
#endif

/* ==== Internal Types ====================================================== */

typedef struct mutexStorage
{
    StaticSemaphore_t memory;
    SemaphoreHandle_t handle; /**< NULL when it isn't set up. */
    embrOsMutexKind_t kind;
} mutexStorage_t;

_Static_assert(
    sizeof(mutexStorage_t) <= EMBR_OS_MUTEX_STORAGE_SIZE,
    "EMBR_OS_MUTEX_STORAGE_SIZE is too small"
);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsMutexInit
(
    embrOsMutexObj_t *pMutex,
    embrOsMutexKind_t kind
)
{
    if (pMutex == NULL ||
        (kind != EMBR_OS_MUTEX_PLAIN && kind != EMBR_OS_MUTEX_RECURSIVE))
    {
        return EMBR_OS_INVALID;
    }
    if (embrOsPortIsInInterrupt())
    {
        return EMBR_OS_CONTEXT;
    }
    mutexStorage_t *pHw   = (mutexStorage_t *)(void *)pMutex->storage;
    pHw->kind             = kind;
    const uint32_t before = embrOsPortBeforeCall();
    pHw->handle = (kind == EMBR_OS_MUTEX_RECURSIVE)
                      ? xSemaphoreCreateRecursiveMutexStatic(&pHw->memory)
                      : xSemaphoreCreateMutexStatic(&pHw->memory);
    embrOsPortAfterCall(before);
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexDeinit
(
    embrOsMutexObj_t *pMutex
)
{
    mutexStorage_t *pHw =
        pMutex == NULL ? NULL : (mutexStorage_t *)(void *)pMutex->storage;
    if (pHw == NULL || pHw->handle == NULL)
    {
        return EMBR_OS_INVALID;
    }
    if (embrOsPortIsInInterrupt())
    {
        return EMBR_OS_CONTEXT;
    }
    if (xSemaphoreGetMutexHolder(pHw->handle) != NULL)
    {
        return EMBR_OS_INVALID;
    }
    vSemaphoreDelete(pHw->handle);
    pHw->handle = NULL;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexLock
(
    embrOsMutexObj_t *pMutex,
    uint32_t          timeoutMs
)
{
    mutexStorage_t *pHw =
        pMutex == NULL ? NULL : (mutexStorage_t *)(void *)pMutex->storage;
    if (pHw == NULL || pHw->handle == NULL)
    {
        return EMBR_OS_INVALID;
    }
    const embrOsContext_t context = embrOsContext();
    if (context != EMBR_OS_CONTEXT_TASK)
    {
        return context == EMBR_OS_CONTEXT_STARTUP ? EMBR_OS_OK
                                                  : EMBR_OS_CONTEXT;
    }
    const TickType_t ticks = embrOsPortTicks(timeoutMs);
    if (pHw->kind == EMBR_OS_MUTEX_RECURSIVE)
    {
        return xSemaphoreTakeRecursive(pHw->handle, ticks) == pdTRUE
                   ? EMBR_OS_OK
                   : EMBR_OS_TIMEOUT;
    }
    // Only this task can make this true or false, so it doesn't change meanwhile.
    if (xSemaphoreGetMutexHolder(pHw->handle) == xTaskGetCurrentTaskHandle())
    {
        return EMBR_OS_INVALID;
    }
    return xSemaphoreTake(pHw->handle, ticks) == pdTRUE ? EMBR_OS_OK
                                                        : EMBR_OS_TIMEOUT;
}

embrOsStatus_t
embrOsMutexUnlock
(
    embrOsMutexObj_t *pMutex
)
{
    mutexStorage_t *pHw =
        pMutex == NULL ? NULL : (mutexStorage_t *)(void *)pMutex->storage;
    if (pHw == NULL || pHw->handle == NULL)
    {
        return EMBR_OS_INVALID;
    }
    const embrOsContext_t context = embrOsContext();
    if (context != EMBR_OS_CONTEXT_TASK)
    {
        return context == EMBR_OS_CONTEXT_STARTUP ? EMBR_OS_OK
                                                  : EMBR_OS_CONTEXT;
    }
    if (xSemaphoreGetMutexHolder(pHw->handle) != xTaskGetCurrentTaskHandle())
    {
        return EMBR_OS_INVALID;
    }
    if (pHw->kind == EMBR_OS_MUTEX_RECURSIVE)
    {
        (void)xSemaphoreGiveRecursive(pHw->handle);
    }
    else
    {
        (void)xSemaphoreGive(pHw->handle);
    }
    return EMBR_OS_OK;
}
