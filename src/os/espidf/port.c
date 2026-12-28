/**
 * @file port.c
 * @brief `kernel/port.h` on ESP-IDF, where the kernel runs before the program does.
 */

/* ==== Application Includes ================================================ */
#include "../kernel/port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>
#include <embr/os/task.h>

/* ==== System Includes ===================================================== */
#include <esp_freertos_hooks.h>
#include <esp_system.h>
#include <esp_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stdatomic.h>

/* ==== Static Variables ==================================================== */

static embrOsFatalFn_t s_onFatal  = NULL;
static void           *s_pOnFatal = NULL;
#if configGENERATE_RUN_TIME_STATS == 1
static volatile uint32_t
    s_wakeUps[configNUMBER_OF_CORES]; /**< Each by its core only. */
static atomic_bool s_bCounting = false;
#endif

/* ==== Forward Declarations ================================================ */

static void s_fatal(const char *pReason, const char *pTask);
#if configGENERATE_RUN_TIME_STATS == 1
static bool s_onIdle(void);
#endif

/* ==== Function Implementations: What Can't Go On ========================== */

void
embrOsOnFatal
(
    embrOsFatalFn_t handler,
    void           *pCtx
)
{
    s_onFatal  = handler;
    s_pOnFatal = pCtx;
}

/** @brief In place of ESP-IDF's weak one: the program hears of it before the restart. */
// NOLINTNEXTLINE(readability-identifier-naming)
void
vApplicationStackOverflowHook
(
    TaskHandle_t pTask,
    char        *pTaskName
)
{
    (void)pTask;
    s_fatal("stack overflow", pTaskName);
}

/* ==== Function Implementations: Idle ====================================== */

embrOsStatus_t
embrOsIdleInfo
(
    embrOsIdleInfo_t *pInfo
)
{
    if (pInfo == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pInfo = (embrOsIdleInfo_t){0};
#if configGENERATE_RUN_TIME_STATS == 1
    // ESP-IDF stops the core itself, once its hooks agree. They don't hear how long.
    if (!atomic_exchange(&s_bCounting, true))
    {
        for (UBaseType_t core = 0U; core < configNUMBER_OF_CORES; ++core)
        {
            if (esp_register_freertos_idle_hook_for_cpu(s_onIdle, core) !=
                ESP_OK)
            {
                return EMBR_OS_NO_MEMORY;
            }
        }
    }
    for (UBaseType_t core = 0U; core < configNUMBER_OF_CORES; ++core)
    {
        pInfo->wakeUps += s_wakeUps[core];
    }
    pInfo->asleepUs = EMBR_OS_ASLEEP_UNKNOWN;
    return EMBR_OS_OK;
#else
    return EMBR_OS_UNSUPPORTED;
#endif
}

#if configGENERATE_RUN_TIME_STATS == 1
/** @brief In each core's idle task, before it stops the core. */
static bool
s_onIdle
(
    void
)
{
    const BaseType_t core = xPortGetCoreID();
    s_wakeUps[core]       = s_wakeUps[core] + 1U;
    return true; // It may stop
}
#endif

/* ==== Function Implementations: The Port ================================== */

bool
embrOsPortIsInInterrupt
(
    void
)
{
    return xPortInIsrContext() != pdFALSE;
}

uint64_t
embrOsPortNowMs
(
    void
)
{
    // FreeRTOS's count and its overflows can't be read together from an interrupt on the
    // other core. This one has 64 bits.
    return (uint64_t)esp_timer_get_time() / 1000U;
}

void
embrOsPortRun
(
    void
)
{
}

uint32_t
embrOsPortBeforeCall
(
    void
)
{
    return 0U; // The scheduler runs before the program does
}

void
embrOsPortAfterCall
(
    uint32_t before
)
{
    (void)before;
}

TaskHandle_t
embrOsPortCreateTask
(
    TaskFunction_t entry,
    const char    *pName,
    size_t         stackBytes,
    void          *pArg,
    UBaseType_t    priority,
    void          *pStack,
    StaticTask_t  *pTcb,
    uint8_t        core
)
{
    // ESP-IDF counts stacks in bytes.
    return xTaskCreateStaticPinnedToCore(
        entry, pName, (uint32_t)stackBytes, pArg, priority,
        (StackType_t *)pStack, pTcb,
        core == EMBR_OS_ANY_CORE ? tskNO_AFFINITY : (BaseType_t)core - 1
    );
}

/* ==== Function Implementations: Spin Locks ================================ */

_Static_assert(
    sizeof(portMUX_TYPE) <= sizeof(embrOsSpinLock_t),
    "embrOsSpinLock_t is too small"
);

void
embrOsSpinLockInit
(
    embrOsSpinLock_t *pLock
)
{
    portMUX_INITIALIZE((portMUX_TYPE *)(void *)pLock->storage);
}

embrOsSpinState_t
embrOsSpinLockTake
(
    embrOsSpinLock_t *pLock
)
{
    portENTER_CRITICAL_SAFE((portMUX_TYPE *)(void *)pLock->storage);
    return 0U; // The kernel keeps what was before
}

void
embrOsSpinLockGive
(
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t state
)
{
    (void)state;
    portEXIT_CRITICAL_SAFE((portMUX_TYPE *)(void *)pLock->storage);
}

/* ==== Static Function Implementations ===================================== */

static void
s_fatal
(
    const char *pReason,
    const char *pTask
)
{
    if (s_onFatal != NULL)
    {
        s_onFatal(s_pOnFatal, pReason, pTask != NULL ? pTask : "");
    }
    esp_system_abort(pReason);
}
