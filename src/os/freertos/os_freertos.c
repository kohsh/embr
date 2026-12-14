/**
 * @file os_freertos.c
 * @ingroup embr_os
 * @brief FreeRTOS backend implementing `embrOsCreate()` and `embrOsOps_t`
 *        (zero globals).
 *
 * Encapsulates all FreeRTOS headers, handle types, and kernel syscalls behind
 * `<embr/os/os.h>`.
 */

/* ==== Application Includes ================================================ */
#include <embr/os/os.h>

/* ==== System Includes ===================================================== */
#include <FreeRTOS.h>
#include <queue.h>
#include <semphr.h>
#include <task.h>

/* ==== Standard Library Includes =========================================== */
#include <stdio.h>

/* ==== Forward Declarations ================================================ */

static void       s_reportFatal(const char *pReason);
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

static const embrOsOps_t freeRtosOsOps = {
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

    embrOs_t os = {.pOps = &freeRtosOsOps, .pCtx = &s_osConfig};
    return os;
}

// NOLINTBEGIN(readability-identifier-naming)

void
vApplicationStackOverflowHook
(
    TaskHandle_t pTask,
    char        *pTaskName
)
{
    (void)pTask;
    char msg[96];
    (void)snprintf(
        msg, sizeof(msg), "\r\n[Embr][FATAL] Stack overflow in task: %s",
        (pTaskName != NULL) ? pTaskName : "?"
    );
    s_reportFatal(msg);
}

void
vApplicationMallocFailedHook
(
    void
)
{
    s_reportFatal("\r\n[Embr][FATAL] FreeRTOS heap allocation failed");
}

// NOLINTEND(readability-identifier-naming)

/* ==== Static Function Implementations ===================================== */

static void
s_reportFatal
(
    const char *pReason
)
{
    if (s_osConfig.onFatal != NULL)
    {
        s_osConfig.onFatal(s_osConfig.pFatalCtx, pReason);
    }
    taskDISABLE_INTERRUPTS();
    for (;;)
    {
    }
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
    return pdMS_TO_TICKS(timeoutMs);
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
    vTaskStartScheduler();
}

static uint32_t
s_osNowMs
(
    void *pCtx
)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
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
        vTaskDelay(pdMS_TO_TICKS(ms));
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
    (void)pCtx;
    TickType_t wake = pdMS_TO_TICKS(*pLastWakeMs);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(periodMs));
    *pLastWakeMs = (uint32_t)(wake * portTICK_PERIOD_MS);
}

static void
s_osEnterCritical
(
    void *pCtx
)
{
    (void)pCtx;
    taskENTER_CRITICAL();
}

static void
s_osExitCritical
(
    void *pCtx
)
{
    (void)pCtx;
    taskEXIT_CRITICAL();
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
        return true;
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
    TaskHandle_t pHandle = NULL;
    if (xTaskCreate(
            entry, pName, (configSTACK_DEPTH_TYPE)stackWords, pArg,
            (UBaseType_t)(tskIDLE_PRIORITY + priority), &pHandle
        ) != pdPASS)
    {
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
        pOutStats->freeBytes = (uint32_t)xPortGetFreeHeapSize();
        pOutStats->minEverFreeBytes =
            (uint32_t)xPortGetMinimumEverFreeHeapSize();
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
    return (uint16_t)uxTaskGetStackHighWaterMark((TaskHandle_t)pTask);
}
