/**
 * @file os_espidf.c
 * @ingroup embr_os
 * @brief ESP-IDF backend implementing `embrOsCreate()` and `embrOsOps_t` on
 *        ESP-IDF's FreeRTOS (SMP).
 *
 * ESP-IDF starts the scheduler before `app_main()`, so `startScheduler`
 * ends the calling task instead; critical sections take a spinlock (both
 * cores); task stacks are given to ESP-IDF in bytes; heap figures come from
 * the heap_caps allocator. `onFatal` hears of a stack overflow before ESP-IDF
 * restarts. A failed allocation isn't fatal here: whoever asked gets NULL.
 */

/* ==== Application Includes ================================================ */
#include "../common/ticks.h"

#include <embr/os/kernel.h>
#include <embr/os/legacy.h>

/* ==== System Includes ===================================================== */
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>
#include <stdio.h>

/* ==== Internal Types ====================================================== */

/** @brief What s_runTask() is to run. Its own allocation, until the task has started. */
typedef struct taskStart
{
    embrOsTaskFn_t entry;
    void          *pArg;
} taskStart_t;

/* ==== Forward Declarations ================================================ */

static void       s_onFatal(void *pCtx, const char *pReason, const char *pTask);
static void       s_runTask(void *pArg);
static TickType_t s_toTicks(uint32_t timeoutMs);
static bool       s_osIsSchedulerRunning(void *pCtx);
static void       s_osStartScheduler(void *pCtx);
static uint32_t   s_osNowMs(void *pCtx);
static void       s_osDelayMs(void *pCtx, uint32_t ms);
static void
s_osDelayUntilMs(void *pCtx, uint32_t *pLastWakeMs, uint32_t periodMs);
static void         s_osEnterCritical(void *pCtx);
static void         s_osExitCritical(void *pCtx);
static embrOsSem_t *s_osSemCreateBinary(void *pCtx);
static bool s_osSemTake(void *pCtx, embrOsSem_t *pSem, uint32_t timeoutMs);
static void s_osSemGive(void *pCtx, embrOsSem_t *pSem);
static void s_osSemGiveFromIsr(void *pCtx, embrOsSem_t *pSem);
static embrOsMutex_t *s_osMutexCreate(void *pCtx);
static bool
s_osMutexLock(void *pCtx, embrOsMutex_t *pMutex, uint32_t timeoutMs);
static void s_osMutexUnlock(void *pCtx, embrOsMutex_t *pMutex);
static embrOsQueue_t *
s_osQueueCreate(void *pCtx, size_t capacity, size_t itemSize);
static bool s_osQueueSend(
    void          *pCtx,
    embrOsQueue_t *pQueue,
    const void    *pItem,
    uint32_t       timeoutMs
);
static bool s_osQueueReceive(
    void          *pCtx,
    embrOsQueue_t *pQueue,
    void          *pItemOut,
    uint32_t       timeoutMs
);
static embrOsTask_t *s_osTaskCreate(
    void          *pCtx,
    embrOsTaskFn_t entry,
    const char    *pName,
    uint32_t       stackWords,
    void          *pArg,
    uint32_t       priority
);
static embrOsTask_t *s_osTaskCurrent(void *pCtx);
static uint32_t      s_osTaskNotifyTake(void *pCtx, uint32_t timeoutMs);
static void          s_osTaskNotifyGive(void *pCtx, embrOsTask_t *pTask);
static void          s_osTaskNotifyGiveFromIsr(void *pCtx, embrOsTask_t *pTask);
static void          s_osGetHeapStats(void *pCtx, embrOsHeapStats_t *pOutStats);
static uint16_t      s_osGetTaskStackHwm(void *pCtx, embrOsTask_t *pTask);

/* ==== Static Constants ==================================================== */

static const embrOsOps_t espIdfOsOps = {
    .isSchedulerRunning    = s_osIsSchedulerRunning,
    .startScheduler        = s_osStartScheduler,
    .nowMs                 = s_osNowMs,
    .delayMs               = s_osDelayMs,
    .delayUntilMs          = s_osDelayUntilMs,
    .enterCritical         = s_osEnterCritical,
    .exitCritical          = s_osExitCritical,
    .semCreateBinary       = s_osSemCreateBinary,
    .semTake               = s_osSemTake,
    .semGive               = s_osSemGive,
    .semGiveFromIsr        = s_osSemGiveFromIsr,
    .mutexCreate           = s_osMutexCreate,
    .mutexLock             = s_osMutexLock,
    .mutexUnlock           = s_osMutexUnlock,
    .queueCreate           = s_osQueueCreate,
    .queueSend             = s_osQueueSend,
    .queueReceive          = s_osQueueReceive,
    .taskCreate            = s_osTaskCreate,
    .taskCurrent           = s_osTaskCurrent,
    .taskNotifyTake        = s_osTaskNotifyTake,
    .taskNotifyGive        = s_osTaskNotifyGive,
    .taskNotifyGiveFromIsr = s_osTaskNotifyGiveFromIsr,
    .getHeapStats          = s_osGetHeapStats,
    .getTaskStackHwm       = s_osGetTaskStackHwm,
};

/* ==== Static Variables ==================================================== */

static embrOsConfig_t s_osConfig = {0};

/** @brief The spinlock behind enterCritical/exitCritical (both cores). */
static portMUX_TYPE s_osCriticalLock = portMUX_INITIALIZER_UNLOCKED;

/* ==== Constants =========================================================== */

/**
 * @brief The interface counts stacks in words of 32 bits, ESP-IDF in bytes: its
 *        `StackType_t` is one byte, unlike FreeRTOS's own on these chips.
 */
#define STACK_WORD_BYTES (4U)

/* ==== Public Function Implementations ===================================== */

embrOs_t
embrOsCreate
(
    const embrOsConfig_t *pCfg
)
{
    if (pCfg != NULL)
    {
        s_osConfig = *pCfg;
    }
    else
    {
        s_osConfig = (embrOsConfig_t){0};
    }

    embrOsOnFatal(s_osConfig.onFatal != NULL ? s_onFatal : NULL, &s_osConfig);
    embrOs_t os = {.pOps = &espIdfOsOps, .pCtx = &s_osConfig};
    return os;
}

/* ==== Static Function Implementations ===================================== */

/** @brief For the older `onFatal`, which gets one line. */
static void
s_onFatal
(
    void       *pCtx,
    const char *pReason,
    const char *pTask
)
{
    const embrOsConfig_t *pCfg = (const embrOsConfig_t *)pCtx;
    char                  msg[96];
    (void)snprintf(
        msg, sizeof msg, "%s%s%s", pReason,
        pTask[0] != '\0' ? " in task: " : "", pTask
    );
    pCfg->onFatal(pCfg->pFatalCtx, msg);
}

static TickType_t
s_toTicks
(
    uint32_t timeoutMs
)
{
    if (timeoutMs == EMBR_OS_WAIT_FOREVER)
    {
        return portMAX_DELAY;
    }
    return embrOsTicksForWait(
        timeoutMs, configTICK_RATE_HZ, portMAX_DELAY - 1U
    );
}

static bool
s_osIsSchedulerRunning
(
    void *pCtx
)
{
    (void)pCtx;
    return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

static void
s_osStartScheduler
(
    void *pCtx
)
{
    (void)pCtx;
    /* ESP-IDF's scheduler already runs (app_main is a task): the tasks
     * created so far carry on; the caller's task ends here. */
    vTaskDelete(NULL);
}

static uint32_t
s_osNowMs
(
    void *pCtx
)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        return embrOsTicksToMs(xTaskGetTickCount(), configTICK_RATE_HZ);
    }

    const embrOsConfig_t *pCfg = (const embrOsConfig_t *)pCtx;
    if (pCfg != NULL && pCfg->preSchedNowMs != NULL)
    {
        return pCfg->preSchedNowMs();
    }
    return 0U;
}

static void
s_osDelayMs
(
    void    *pCtx,
    uint32_t ms
)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskDelay(s_toTicks(ms));
        return;
    }

    const embrOsConfig_t *pCfg = (const embrOsConfig_t *)pCtx;
    if (pCfg != NULL && pCfg->preSchedDelayMs != NULL)
    {
        pCfg->preSchedDelayMs(ms);
    }
}

static void
s_osDelayUntilMs
(
    void     *pCtx,
    uint32_t *pLastWakeMs,
    uint32_t  periodMs
)
{
    const uint32_t dueMs = *pLastWakeMs + periodMs;
    *pLastWakeMs         = dueMs;
    const uint32_t ticks =
        embrOsTicksUntil(s_osNowMs(pCtx), dueMs, configTICK_RATE_HZ);
    if (ticks != 0U)
    {
        vTaskDelay(ticks);
    }
}

static void
s_osEnterCritical
(
    void *pCtx
)
{
    (void)pCtx;
    taskENTER_CRITICAL(&s_osCriticalLock);
}

static void
s_osExitCritical
(
    void *pCtx
)
{
    (void)pCtx;
    taskEXIT_CRITICAL(&s_osCriticalLock);
}

static embrOsSem_t *
s_osSemCreateBinary
(
    void *pCtx
)
{
    (void)pCtx;
    return (embrOsSem_t *)xSemaphoreCreateBinary();
}

static bool
s_osSemTake
(
    void        *pCtx,
    embrOsSem_t *pSem,
    uint32_t     timeoutMs
)
{
    (void)pCtx;
    if (pSem == NULL)
    {
        return false;
    }
    return xSemaphoreTake((SemaphoreHandle_t)pSem, s_toTicks(timeoutMs)) ==
           pdTRUE;
}

static void
s_osSemGive
(
    void        *pCtx,
    embrOsSem_t *pSem
)
{
    (void)pCtx;
    if (pSem != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)pSem);
    }
}

static void
s_osSemGiveFromIsr
(
    void        *pCtx,
    embrOsSem_t *pSem
)
{
    (void)pCtx;
    if (pSem != NULL)
    {
        BaseType_t woken = pdFALSE;
        (void)xSemaphoreGiveFromISR((SemaphoreHandle_t)pSem, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static embrOsMutex_t *
s_osMutexCreate
(
    void *pCtx
)
{
    (void)pCtx;
    return (embrOsMutex_t *)xSemaphoreCreateMutex();
}

static bool
s_osMutexLock
(
    void          *pCtx,
    embrOsMutex_t *pMutex,
    uint32_t       timeoutMs
)
{
    (void)pCtx;
    if (pMutex == NULL)
    {
        return false; // It was never created: nothing is protected
    }
    return xSemaphoreTake((SemaphoreHandle_t)pMutex, s_toTicks(timeoutMs)) ==
           pdTRUE;
}

static void
s_osMutexUnlock
(
    void          *pCtx,
    embrOsMutex_t *pMutex
)
{
    (void)pCtx;
    if (pMutex != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)pMutex);
    }
}

static embrOsQueue_t *
s_osQueueCreate
(
    void  *pCtx,
    size_t capacity,
    size_t itemSize
)
{
    (void)pCtx;
    return (embrOsQueue_t *)xQueueCreate(
        (UBaseType_t)capacity, (UBaseType_t)itemSize
    );
}

static bool
s_osQueueSend
(
    void          *pCtx,
    embrOsQueue_t *pQueue,
    const void    *pItem,
    uint32_t       timeoutMs
)
{
    (void)pCtx;
    if (pQueue == NULL || pItem == NULL)
    {
        return false;
    }
    return xQueueSend((QueueHandle_t)pQueue, pItem, s_toTicks(timeoutMs)) ==
           pdPASS;
}

static bool
s_osQueueReceive
(
    void          *pCtx,
    embrOsQueue_t *pQueue,
    void          *pItemOut,
    uint32_t       timeoutMs
)
{
    (void)pCtx;
    if (pQueue == NULL || pItemOut == NULL)
    {
        return false;
    }
    return xQueueReceive(
               (QueueHandle_t)pQueue, pItemOut, s_toTicks(timeoutMs)
           ) == pdPASS;
}

/** @brief Every task starts here, so that one whose function returns simply ends. */
static void
s_runTask
(
    void *pArg
)
{
    const taskStart_t start = *(const taskStart_t *)pArg;
    vPortFree(pArg);
    start.entry(start.pArg);
    vTaskDelete(NULL);
}

static embrOsTask_t *
s_osTaskCreate
(
    void          *pCtx,
    embrOsTaskFn_t entry,
    const char    *pName,
    uint32_t       stackWords,
    void          *pArg,
    uint32_t       priority
)
{
    (void)pCtx;
    taskStart_t *pStart = (taskStart_t *)pvPortMalloc(sizeof *pStart);
    if (pStart == NULL)
    {
        return NULL;
    }
    *pStart = (taskStart_t){.entry = entry, .pArg = pArg};

    TaskHandle_t pHandle = NULL;
    if (xTaskCreate(
            s_runTask, pName,
            (configSTACK_DEPTH_TYPE)(stackWords * STACK_WORD_BYTES), pStart,
            (UBaseType_t)(tskIDLE_PRIORITY + priority), &pHandle
        ) != pdPASS)
    {
        vPortFree(pStart);
        return NULL;
    }
    return (embrOsTask_t *)pHandle;
}

static embrOsTask_t *
s_osTaskCurrent
(
    void *pCtx
)
{
    (void)pCtx;
    return (embrOsTask_t *)xTaskGetCurrentTaskHandle();
}

static uint32_t
s_osTaskNotifyTake
(
    void    *pCtx,
    uint32_t timeoutMs
)
{
    (void)pCtx;
    return (uint32_t)ulTaskNotifyTake(pdTRUE, s_toTicks(timeoutMs));
}

static void
s_osTaskNotifyGive
(
    void         *pCtx,
    embrOsTask_t *pTask
)
{
    (void)pCtx;
    if (pTask != NULL)
    {
        (void)xTaskNotifyGive((TaskHandle_t)pTask);
    }
}

static void
s_osTaskNotifyGiveFromIsr
(
    void         *pCtx,
    embrOsTask_t *pTask
)
{
    (void)pCtx;
    if (pTask != NULL)
    {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR((TaskHandle_t)pTask, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static void
s_osGetHeapStats
(
    void              *pCtx,
    embrOsHeapStats_t *pOutStats
)
{
    (void)pCtx;
    if (pOutStats != NULL)
    {
        pOutStats->freeBytes =
            (uint32_t)heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
        pOutStats->minEverFreeBytes =
            (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT);
    }
}

static uint16_t
s_osGetTaskStackHwm
(
    void         *pCtx,
    embrOsTask_t *pTask
)
{
    (void)pCtx;
    const uint32_t words =
        uxTaskGetStackHighWaterMark((TaskHandle_t)pTask) / STACK_WORD_BYTES;
    return words < UINT16_MAX ? (uint16_t)words : UINT16_MAX;
}
