/**
 * @file port.c
 * @brief `kernel/port.h` on FreeRTOS, one core.
 */

/* ==== Application Includes ================================================ */
#include "../kernel/port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>

/* ==== Macros ============================================================== */

/* From tasks and interrupts, and nested. A port whose interrupts don't nest (RISC-V on the
 * RP2350) has no mask for use in them, and FreeRTOS makes up one that does nothing. */
#if portHAS_NESTED_INTERRUPTS == 1
#define MASK_INTERRUPTS()        portSET_INTERRUPT_MASK_FROM_ISR()
#define UNMASK_INTERRUPTS(state) portCLEAR_INTERRUPT_MASK_FROM_ISR(state)
#else
#define MASK_INTERRUPTS()        portSET_INTERRUPT_MASK()
#define UNMASK_INTERRUPTS(state) portCLEAR_INTERRUPT_MASK(state)
#endif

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

// NOLINTBEGIN(readability-identifier-naming)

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

#if configUSE_IDLE_HOOK == 1
/**
 * @brief Stops the core until the next interrupt: the idle task has nothing else to do.
 *        A program that needs the hook for itself defines it, and this one goes.
 */
__attribute__((weak)) void
vApplicationIdleHook
(
    void
)
{
    __sync_synchronize();
    __asm volatile("wfi"); // The same word on Arm and RISC-V
}
#endif

#if configUSE_TICKLESS_IDLE == 2
/** @brief Without embrOsHalPowerStart(), which brings its own, the tick goes on. */
__attribute__((weak)) void
embrOsFreertosSuppressTicks
(
    unsigned long idleTicks
)
{
    (void)idleTicks;
}
#endif

void
vApplicationMallocFailedHook
(
    void
)
{
    s_fatal("out of heap", NULL);
}

// NOLINTEND(readability-identifier-naming)

/* ==== Function Implementations: The Port ================================== */

bool
embrOsPortIsInInterrupt
(
    void
)
{
#if defined(__riscv)
    // Hazard3 keeps the interrupt it serves in MEICONTEXT; bit 15 is "none".
    uint32_t context = 0U;
    __asm volatile("csrr %0, 0xbe5" : "=r"(context));
    return (context & (1UL << 15U)) == 0U;
#else
    uint32_t ipsr = 0U;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0U;
#endif
}

uint64_t
embrOsPortNowMs
(
    void
)
{
    // The count and how often it has started over belong together. No interrupt that may
    // call the kernel can come between them.
    TimeOut_t         now;
    const UBaseType_t state = MASK_INTERRUPTS();
    vTaskInternalSetTimeOutState(&now);
    UNMASK_INTERRUPTS(state);
    const uint64_t ticks = ((uint64_t)(uint32_t)now.xOverflowCount << 32U) |
                           (uint32_t)now.xTimeOnEntering;
    // Split, or the product passes 64 bits after some hundred years at 1 MHz.
    return ((ticks / configTICK_RATE_HZ) * 1000U) +
           (((ticks % configTICK_RATE_HZ) * 1000U) / configTICK_RATE_HZ);
}

void
embrOsPortRun
(
    void
)
{
    vTaskStartScheduler();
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
    (void)core; // There is one
    return xTaskCreateStatic(
        entry, pName,
        (configSTACK_DEPTH_TYPE)(stackBytes / sizeof(StackType_t)), pArg,
        priority, (StackType_t *)pStack, pTcb
    );
}

uint32_t
embrOsPortBeforeCall
(
    void
)
{
    const UBaseType_t before = MASK_INTERRUPTS();
    UNMASK_INTERRUPTS(before);
    return (uint32_t)before;
}

void
embrOsPortAfterCall
(
    uint32_t before
)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
    {
        UNMASK_INTERRUPTS((UBaseType_t)before);
    }
}

/* ==== Function Implementations: Spin Locks ================================ */

void
embrOsSpinLockInit
(
    embrOsSpinLock_t *pLock
)
{
    *pLock = (embrOsSpinLock_t){0};
}

embrOsSpinState_t
embrOsSpinLockTake
(
    embrOsSpinLock_t *pLock
)
{
    (void)pLock; // On one core, whoever has interrupts off is alone
    return (embrOsSpinState_t)MASK_INTERRUPTS();
}

void
embrOsSpinLockGive
(
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t state
)
{
    (void)pLock;
    UNMASK_INTERRUPTS(state);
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
    taskDISABLE_INTERRUPTS();
    for (;;)
    {
    }
}
