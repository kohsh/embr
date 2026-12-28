/**
 * @file port.c
 * @brief `kernel/port.h` on FreeRTOS, on one core or on both of the RP2350.
 */

/* ==== Application Includes ================================================ */
#include "../kernel/port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>
#include <embr/os/task.h>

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

/* The timer of the tick, on every Cortex-M. */
/* The RP2350's TIMER0, in microseconds. */
#define RP2350_TIMERAWH (*(volatile const uint32_t *)0x400B0024UL)
#define RP2350_TIMERAWL (*(volatile const uint32_t *)0x400B0028UL)
#define SYSTICK_VALUE   (*(volatile const uint32_t *)0xE000E018UL)
#define SCB_ICSR        (*(volatile const uint32_t *)0xE000ED04UL)
#define ICSR_PENDSTSET  (1UL << 26U)
#define NVIC_ISER       ((volatile const uint32_t *)0xE000E100UL)
#define NVIC_ISPR       ((volatile const uint32_t *)0xE000E200UL)
#define NVIC_WORDS 8U /**< 256 interrupts; those that a chip lacks read as 0. */

/* ==== Function Prototypes ================================================= */

/**
 * @brief Microseconds since the kernel's start, by the timer of the tick. For the kernel, with
 *        its interrupts off: `portGET_RUN_TIME_COUNTER_VALUE()` in a FreeRTOSConfig.h, as
 *        Embr's own has it with `EMBR_OS_CPU_STATS`. In this file, as the kernel, which is
 *        linked last, may be the only one to call it.
 */
uint64_t embrOsFreertosRunTime(void);

/* ==== Static Variables ==================================================== */

static embrOsFatalFn_t s_onFatal  = NULL;
static void           *s_pOnFatal = NULL;
/* By core, written by its idle task alone, with interrupts held back. */
static volatile uint64_t s_asleepUs[configNUMBER_OF_CORES];
static volatile uint32_t s_wakeUps[configNUMBER_OF_CORES];

/* ==== Forward Declarations ================================================ */

static void s_fatal(const char *pReason, const char *pTask);

/* ==== Inline Functions ==================================================== */

/** @brief Holds back every interrupt; "wfi" still sees them. What s_releaseInterrupts() needs. */
static inline uint32_t
s_holdInterrupts
(
    void
)
{
    uint32_t state = 0U;
#if defined(__riscv)
    __asm volatile("csrrci %0, mstatus, 8" : "=r"(state)::"memory");
#else
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(state)::"memory");
#endif
    return state;
}

static inline void
s_releaseInterrupts
(
    uint32_t state
)
{
#if defined(__riscv)
    __asm volatile("csrs mstatus, %0" ::"r"(state & 8U) : "memory");
#else
    __asm volatile("msr primask, %0" ::"r"(state) : "memory");
#endif
}

/** @brief Whether an interrupt that is held back would run now. */
static inline bool
s_isInterruptDue
(
    void
)
{
#if defined(__riscv)
    uint32_t due     = 0U;
    uint32_t enabled = 0U;
    __asm volatile("csrr %0, mip" : "=r"(due));
    __asm volatile("csrr %0, mie" : "=r"(enabled));
    return (due & enabled) != 0U;
#else
    if ((SCB_ICSR & ICSR_PENDSTSET) != 0U)
    {
        return true;
    }
    for (uint32_t i = 0U; i < NVIC_WORDS; ++i)
    {
        if ((NVIC_ISPR[i] & NVIC_ISER[i]) != 0U)
        {
            return true;
        }
    }
    return false;
#endif
}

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
#if configGENERATE_RUN_TIME_STATS == 1
    // An interrupt ends the wait also while it is held back, and runs after the second look at
    // the clock: only the time in which nothing runs counts.
    const uint32_t state = s_holdInterrupts();
    const uint64_t start = embrOsFreertosRunTime();
    __asm volatile("wfi");
    const uint64_t slept = embrOsFreertosRunTime() - start;
    const uint32_t core  = (uint32_t)portGET_CORE_ID();
    s_asleepUs[core]     = s_asleepUs[core] + slept;
    // It may also end for nothing, and does in an emulator.
    s_wakeUps[core] = s_wakeUps[core] + (s_isInterruptDue() ? 1U : 0U);
    s_releaseInterrupts(state);
#else
    __asm volatile("wfi"); // The same word on Arm and RISC-V
#endif
}

#if configUSE_PASSIVE_IDLE_HOOK == 1
void vApplicationPassiveIdleHook(void);

/** @brief The same on the cores that don't have the tick. */
__attribute__((weak)) void
vApplicationPassiveIdleHook
(
    void
)
{
    vApplicationIdleHook();
}
#endif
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
    for (uint32_t core = 0U; core < (uint32_t)configNUMBER_OF_CORES; ++core)
    {
        // Its idle task may add to it in between, which takes two writes.
        uint64_t asleepUs = 0U;
        do
        {
            asleepUs = s_asleepUs[core];
        } while (asleepUs != s_asleepUs[core]);
        pInfo->asleepUs += asleepUs;
        pInfo->wakeUps  += s_wakeUps[core];
    }
    return configGENERATE_RUN_TIME_STATS == 1 && configUSE_IDLE_HOOK == 1
               ? EMBR_OS_OK
               : EMBR_OS_UNSUPPORTED;
}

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
    TimeOut_t now;
    TimeOut_t again;
    do
    {
        const UBaseType_t state = MASK_INTERRUPTS();
        vTaskInternalSetTimeOutState(&now);
        vTaskInternalSetTimeOutState(&again);
        UNMASK_INTERRUPTS(state);
        // Another core may count meanwhile.
    } while (now.xOverflowCount != again.xOverflowCount);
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

#if configNUMBER_OF_CORES > 1
/** @brief By the chip's timer: the tick's own belongs to one of the cores. */
uint64_t
embrOsFreertosRunTime
(
    void
)
{
    uint32_t high = RP2350_TIMERAWH;
    for (;;)
    {
        const uint32_t low  = RP2350_TIMERAWL;
        const uint32_t then = RP2350_TIMERAWH;
        if (then == high)
        {
            return ((uint64_t)high << 32U) | low;
        }
        high = then;
    }
}
#elif !defined(__riscv) // rp2350_riscv_tick.c has the other
uint64_t
embrOsFreertosRunTime
(
    void
)
{
    const uint32_t perTick = configCPU_CLOCK_HZ / configTICK_RATE_HZ;
    TimeOut_t      ticks;
    vTaskInternalSetTimeOutState(&ticks);
    uint32_t left = SYSTICK_VALUE;
    uint32_t due  = 0U;
    if ((SCB_ICSR & ICSR_PENDSTSET) != 0U)
    {
        // It has started over, and the kernel doesn't know yet. Perhaps since the first look.
        due  = 1U;
        left = SYSTICK_VALUE;
    }
    const uint32_t passed = left < perTick ? perTick - 1U - left : 0U;
    const uint64_t whole  = (((uint64_t)(uint32_t)ticks.xOverflowCount << 32U) |
                             (uint32_t)ticks.xTimeOnEntering) +
                            due;
    return ((whole * 1000000U) / configTICK_RATE_HZ) +
           (passed / (configCPU_CLOCK_HZ / 1000000U));
}
#endif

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
#if configNUMBER_OF_CORES > 1
    return xTaskCreateStaticAffinitySet(
        entry, pName,
        (configSTACK_DEPTH_TYPE)(stackBytes / sizeof(StackType_t)), pArg,
        priority, (StackType_t *)pStack, pTcb,
        core == EMBR_OS_ANY_CORE ? tskNO_AFFINITY
                                 : (UBaseType_t)1U << (core - 1U)
    );
#else
    (void)core; // There is one
    return xTaskCreateStatic(
        entry, pName,
        (configSTACK_DEPTH_TYPE)(stackBytes / sizeof(StackType_t)), pArg,
        priority, (StackType_t *)pStack, pTcb
    );
#endif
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
    // On one core, whoever has interrupts off is alone.
    const embrOsSpinState_t state = (embrOsSpinState_t)MASK_INTERRUPTS();
#if configNUMBER_OF_CORES > 1
    while (__atomic_exchange_n(&pLock->storage[0], 1U, __ATOMIC_ACQUIRE) != 0U)
    {
    }
#else
    (void)pLock;
#endif
    return state;
}

void
embrOsSpinLockGive
(
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t state
)
{
#if configNUMBER_OF_CORES > 1
    __atomic_store_n(&pLock->storage[0], 0U, __ATOMIC_RELEASE);
#else
    (void)pLock;
#endif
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
