/**
 * @file rp2350_flash_safety.c
 * @brief Keeps the other core out of the RP2350's flash while one erases or programs it.
 *
 * Nothing can be read from the flash meanwhile, code included. The Pico SDK's
 * flash_safe_execute() asks a helper for that, and this is the one for FreeRTOS on both cores:
 * a task of the highest priority goes to the other core, and waits there in RAM with
 * interrupts off. The SDK's own makes and deletes a task for each call.
 */

/* ==== Library Includes ==================================================== */
#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>

/* ==== System Includes ===================================================== */
#include <hardware/sync.h>
#include <pico/error.h>
#include <pico/flash.h>
#include <pico/platform.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

#define PARK_STACK_WORDS (2U * configMINIMAL_STACK_SIZE)

/* ==== Internal Types ====================================================== */

/** @brief How far the two cores are. */
typedef enum parkState
{
    PARK_IDLE,   /**< Nobody writes. */
    PARK_ASKED,  /**< The other core shall park. */
    PARK_PARKED, /**< It has, and runs from RAM until this is over. */
} parkState_t;

/* ==== Function Prototypes ================================================= */

/** @brief The SDK has one of its own, which is weak. */
flash_safety_helper_t *get_flash_safety_helper(void);

/** @brief Named by the build, so that the linker takes this file. */
extern const uint8_t embrOsFreertosRp2350FlashSafetyAnchor;
const uint8_t        embrOsFreertosRp2350FlashSafetyAnchor = 0U;

/* ==== Forward Declarations ================================================ */

static bool s_initCore(bool bInit);
static int  s_enter(uint32_t timeoutMs);
static int  s_exit(uint32_t timeoutMs);
static void s_prepare(void);
static void s_giveBack(void);
static void s_park(void *pUnused);

/* ==== Static Variables ==================================================== */

static StaticSemaphore_t s_mutexMemory;
static SemaphoreHandle_t s_mutex = NULL; /**< One writer at a time. */
static StaticTask_t      s_taskMemory;
static StackType_t       s_stack[PARK_STACK_WORDS];
static TaskHandle_t      s_task  = NULL;
static uint32_t          s_state = PARK_IDLE; /**< A parkState_t, atomic. */
/* The writer's, while it has the mutex. */
static UBaseType_t s_affinity   = tskNO_AFFINITY;
static UBaseType_t s_priority   = 0U;
static uint32_t    s_interrupts = 0U;
static bool        s_bAlone     = false;

/* ==== Function Implementations ============================================ */

flash_safety_helper_t *
get_flash_safety_helper
(
    void
)
{
    static flash_safety_helper_t s_helper = {
        .core_init_deinit           = s_initCore,
        .enter_safe_zone_timeout_ms = s_enter,
        .exit_safe_zone_timeout_ms  = s_exit,
    };
    return &s_helper;
}

/* ==== Static Function Implementations ===================================== */

/** @brief Nothing to do for a core: tasks run on both. */
static bool
s_initCore
(
    bool bInit
)
{
    (void)bInit;
    return true;
}

/** @brief From here to s_exit() nothing else runs, on neither core. */
static int
s_enter
(
    uint32_t timeoutMs
)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
    {
        s_bAlone     = true; // The kernel starts the other core
        s_interrupts = save_and_disable_interrupts();
        return PICO_OK;
    }
    s_prepare();
    const TickType_t ticks = pdMS_TO_TICKS(timeoutMs) + 1U;
    if (xSemaphoreTake(s_mutex, ticks) != pdTRUE)
    {
        return PICO_ERROR_TIMEOUT;
    }
    s_bAlone = false;
    if (s_task == NULL)
    {
        s_task = xTaskCreateStatic(
            s_park, "flash", PARK_STACK_WORDS, NULL, configMAX_PRIORITIES - 1,
            s_stack, &s_taskMemory
        );
    }
    // Nobody may keep this task from going on while the other core waits for it.
    s_priority = uxTaskBasePriorityGet(NULL);
    vTaskPrioritySet(NULL, configMAX_PRIORITIES - 1);
    // Stay on this core, and send the other task to the other one.
    const UBaseType_t core = (UBaseType_t)portGET_CORE_ID();
    s_affinity             = vTaskCoreAffinityGet(NULL);
    vTaskCoreAffinitySet(NULL, (UBaseType_t)1U << core);
    vTaskCoreAffinitySet(s_task, (UBaseType_t)1U << (core ^ 1U));
    __atomic_store_n(&s_state, PARK_ASKED, __ATOMIC_RELEASE);
    (void)xTaskNotifyGive(s_task);

    const TickType_t start = xTaskGetTickCount();
    while (__atomic_load_n(&s_state, __ATOMIC_ACQUIRE) != PARK_PARKED)
    {
        uint32_t asked = PARK_ASKED;
        if ((xTaskGetTickCount() - start) > ticks &&
            __atomic_compare_exchange_n(
                &s_state, &asked, PARK_IDLE, false, __ATOMIC_ACQ_REL,
                __ATOMIC_ACQUIRE
            ))
        {
            s_giveBack();
            return PICO_ERROR_TIMEOUT;
        }
    }
    s_interrupts = save_and_disable_interrupts();
    return PICO_OK;
}

static int
s_exit
(
    uint32_t timeoutMs
)
{
    (void)timeoutMs;
    if (s_bAlone)
    {
        restore_interrupts(s_interrupts);
        return PICO_OK;
    }
    const uint32_t interrupts = s_interrupts;
    __atomic_store_n(&s_state, PARK_IDLE, __ATOMIC_RELEASE);
    restore_interrupts(interrupts);
    s_giveBack();
    return PICO_OK;
}

/** @brief Makes the mutex, once. */
static void
s_prepare
(
    void
)
{
    taskENTER_CRITICAL();
    if (s_mutex == NULL)
    {
        s_mutex = xSemaphoreCreateMutexStatic(&s_mutexMemory);
    }
    taskEXIT_CRITICAL();
}

/** @brief The writer may run on its cores again, and another one may write. */
static void
s_giveBack
(
    void
)
{
    vTaskCoreAffinitySet(NULL, s_affinity);
    vTaskPrioritySet(NULL, s_priority);
    (void)xSemaphoreGive(s_mutex);
}

/** @brief Holds its core in RAM until the writer is done. Calls nothing: that would be flash. */
static void __no_inline_not_in_flash_func(s_hold)(void)
{
    const uint32_t interrupts = save_and_disable_interrupts();
    uint32_t       asked      = PARK_ASKED;
    if (__atomic_compare_exchange_n(
            &s_state, &asked, PARK_PARKED, false, __ATOMIC_ACQ_REL,
            __ATOMIC_ACQUIRE
        ))
    {
        while (__atomic_load_n(&s_state, __ATOMIC_ACQUIRE) == PARK_PARKED)
        {
        }
    }
    restore_interrupts(interrupts);
}

/** @brief The task that takes the other core. */
static void
s_park
(
    void *pUnused
)
{
    (void)pUnused;
    for (;;)
    {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        s_hold();
    }
}
