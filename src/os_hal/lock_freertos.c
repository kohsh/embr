/**
 * @file lock_freertos.c
 * @ingroup embr_hal
 * @brief The HAL objects' lock as a FreeRTOS mutex in the object's own memory:
 *        a waiting task sleeps, and the holder inherits its priority.
 *
 * HAL objects are made before the scheduler starts, when every FreeRTOS call that
 * enters a critical section leaves interrupts masked: the tick would stop, and
 * the first delay never end. So embrHalLockInit() calls nothing, and the first
 * task that takes the lock makes the mutex.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/lock.h>

/* ==== System Includes ===================================================== */
#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#else
#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>
#endif

/* ==== Constants =========================================================== */

#if configSUPPORT_STATIC_ALLOCATION != 1 || configUSE_MUTEXES != 1
#error                                                                         \
    "EMBR_HAL_THREAD_SAFE needs configSUPPORT_STATIC_ALLOCATION and configUSE_MUTEXES"
#endif

/* ==== Internal Types ====================================================== */

/** @brief What is in an `embrHalLock_t`. */
typedef struct freeRtosLock
{
    StaticSemaphore_t mutex; /**< First: its address is the handle. */
    volatile uint32_t ready; /**< 1 once the mutex is made. */
} freeRtosLock_t;

_Static_assert(
    sizeof(freeRtosLock_t) <= EMBR_HAL_LOCK_STORAGE_SIZE,
    "EMBR_HAL_LOCK_STORAGE_SIZE is too small"
);

/* ==== Static Variables ==================================================== */

#ifdef ESP_PLATFORM
/** @brief Guards the making of any lock's mutex, on both cores. */
static portMUX_TYPE s_makeMux = portMUX_INITIALIZER_UNLOCKED;
#define LOCK_ENTER_CRITICAL() taskENTER_CRITICAL(&s_makeMux)
#define LOCK_EXIT_CRITICAL()  taskEXIT_CRITICAL(&s_makeMux)
#else
#define LOCK_ENTER_CRITICAL() taskENTER_CRITICAL()
#define LOCK_EXIT_CRITICAL()  taskEXIT_CRITICAL()
#endif

/* ==== Forward Declarations ================================================ */

static bool              s_isScheduling(void);
static SemaphoreHandle_t s_mutex(embrHalLock_t *pLock);

/* ==== Function Implementations ============================================ */

void
embrHalLockInit
(
    embrHalLock_t *pLock
)
{
    freeRtosLock_t *pHw = (freeRtosLock_t *)(void *)pLock->storage;
    embrHalAtomicStoreU32Rel(&pHw->ready, 0U);
}

bool
embrHalLockTake
(
    embrHalLock_t *pLock,
    uint32_t       timeoutMs
)
{
    if (!s_isScheduling())
    {
        return true;
    }
    TickType_t ticks = portMAX_DELAY;
    if (timeoutMs != EMBR_HAL_WAIT_FOREVER)
    {
        // In 64 bits, and rounded up: never less than asked.
        const uint64_t wanted =
            (((uint64_t)timeoutMs * configTICK_RATE_HZ) + 999U) / 1000U;
        ticks = (wanted < portMAX_DELAY) ? (TickType_t)wanted
                                         : (portMAX_DELAY - 1U);
    }
    return xSemaphoreTake(s_mutex(pLock), ticks) == pdTRUE;
}

void
embrHalLockGive
(
    embrHalLock_t *pLock
)
{
    if (s_isScheduling())
    {
        (void)xSemaphoreGive(s_mutex(pLock));
    }
}

/* ==== Static Function Implementations ===================================== */

/** @brief Whether tasks run. Before that, nobody shares anything. */
static bool
s_isScheduling
(
    void
)
{
    return xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED;
}

/** @brief The mutex, made on its first use. */
static SemaphoreHandle_t
s_mutex
(
    embrHalLock_t *pLock
)
{
    freeRtosLock_t *pHw = (freeRtosLock_t *)(void *)pLock->storage;
    if (embrHalAtomicLoadU32Acq(&pHw->ready) == 0U)
    {
        LOCK_ENTER_CRITICAL();
        if (pHw->ready == 0U)
        {
            (void)xSemaphoreCreateMutexStatic(&pHw->mutex);
            embrHalAtomicStoreU32Rel(&pHw->ready, 1U);
        }
        LOCK_EXIT_CRITICAL();
    }
    return (SemaphoreHandle_t)&pHw->mutex;
}
