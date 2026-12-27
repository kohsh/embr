/**
 * @file port.c
 * @brief `kernel/port.h` on ESP-IDF, where the kernel runs before the program does.
 */

/* ==== Application Includes ================================================ */
#include "../kernel/port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>
#include <embr/os/task.h>

/* ==== System Includes ===================================================== */
#include <esp_system.h>
#include <esp_timer.h>

/* ==== Static Variables ==================================================== */

static embrOsFatalFn_t s_onFatal  = NULL;
static void           *s_pOnFatal = NULL;

/* ==== Forward Declarations ================================================ */

static void s_fatal(const char *pReason, const char *pTask);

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
