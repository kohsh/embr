/**
 * @file main.c
 * @brief The Pico 2's second core, started with the SDK's own call: the mailbox between the
 *        two, a doorbell that interrupts the other one, and a number that both count up.
 *        On RISC-V also what each core has of its own there: a software interrupt and a timer.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>

/* ==== System Includes ===================================================== */
#include <hardware/irq.h>
#include <hardware/sync.h>
#include <pico/multicore.h>
#if defined(__riscv)
#include <hardware/riscv.h>
#include <hardware/riscv_platform_timer.h>
#include <hardware/structs/sio.h>
#endif

/* ==== Constants =========================================================== */

#define ROUNDS   20000U
#define QUESTION 41U
#define BELL     3U
#define LAST     101U /**< This ring's interrupt never ends. */

/* ==== Static Variables ==================================================== */

static spin_lock_t      *s_pLock  = NULL;
static volatile uint32_t s_count  = 0U; /**< Under s_pLock. */
static volatile uint32_t s_rings  = 0U; /**< Core 1's alone. */
static volatile uint32_t s_ringer = 0U;
#if defined(__riscv)
/* By core, each written by its own interrupts alone. */
static volatile uint32_t s_softs[NUM_CORES];
static volatile uint32_t s_alarms[NUM_CORES];
#endif

/* ==== Forward Declarations ================================================ */

static void s_core1(void);
static void s_onBell(void);
static void s_countUp(void);
#if defined(__riscv)
static void s_enableOwn(void);
static void s_checkOwn(void);
static void s_onAlarm(void);
void        isr_riscv_machine_soft_irq(void);
#endif

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("two_cores");
    s_pLock = spin_lock_init((uint)spin_lock_claim_unused(true));
    embrExampleRequire(get_core_num() == 0U, "started on the wrong core");

    // Twice: it can be stopped, and started anew.
    for (uint32_t start = 0U; start < 2U; ++start)
    {
        s_count = 0U;
        s_rings = 0U;
        multicore_reset_core1();
        multicore_launch_core1(s_core1);
        multicore_fifo_push_blocking(QUESTION);
        embrExampleRequire(
            multicore_fifo_pop_blocking() == QUESTION + 1U, "a wrong answer"
        );
        s_countUp();
        (void)multicore_fifo_pop_blocking(); // It has counted, too
        embrExamplePrintValue("count", s_count);
        embrExampleRequire(s_count == 2U * ROUNDS, "a count is lost");

        for (uint32_t ring = 1U; ring <= 100U; ++ring)
        {
            multicore_doorbell_set_other_core(BELL);
            while (embrHalAtomicLoadU32Acq(&s_rings) != ring)
            {
            }
        }
        embrExampleRequire(s_ringer == 1U, "it rang on the wrong core");
#if defined(__riscv)
        s_checkOwn();
#endif
        // Stopped in the middle of an interrupt, it has to start anew nevertheless.
        multicore_doorbell_set_other_core(BELL);
        while (embrHalAtomicLoadU32Acq(&s_rings) != LAST)
        {
        }
    }
    multicore_reset_core1();
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

/** @brief The second core's program. */
static void
s_core1
(
    void
)
{
    const uint32_t irq = multicore_doorbell_irq_num(BELL);
    irq_set_exclusive_handler(irq, s_onBell);
    irq_set_enabled(irq, true);
#if defined(__riscv)
    s_enableOwn();
#endif
    multicore_fifo_push_blocking(multicore_fifo_pop_blocking() + 1U);
    s_countUp();
    multicore_fifo_push_blocking(0U);
    for (;;)
    {
        __wfi();
    }
}

static void
s_onBell
(
    void
)
{
    multicore_doorbell_clear_current_core(BELL);
    s_ringer = get_core_num();
    embrHalAtomicStoreU32Rel(&s_rings, s_rings + 1U);
    if (s_rings == LAST)
    {
        for (;;)
        {
        }
    }
}

/** @brief Both do this at once. */
static void
s_countUp
(
    void
)
{
    for (uint32_t i = 0U; i < ROUNDS; ++i)
    {
        const uint32_t state = spin_lock_blocking(s_pLock);
        s_count              = s_count + 1U;
        spin_unlock(s_pLock, state);
    }
}

#if defined(__riscv)
/** @brief On the core that calls it. Both share the handlers. */
static void
s_enableOwn
(
    void
)
{
    riscv_timer_set_mtimecmp(UINT64_MAX);
    irq_set_exclusive_handler(SIO_IRQ_MTIMECMP, s_onAlarm);
    irq_set_enabled(SIO_IRQ_MTIMECMP, true);
    riscv_set_csr(mie, RVCSR_MIE_MSIE_BITS);
}

/** @brief On the first core, which would take what is meant for the second one. */
static void
s_checkOwn
(
    void
)
{
    for (uint32_t core = 0U; core < NUM_CORES; ++core)
    {
        s_softs[core]  = 0U;
        s_alarms[core] = 0U;
    }
    s_enableOwn();
    for (uint32_t round = 1U; round <= 100U; ++round)
    {
        sio_hw->riscv_softirq = SIO_RISCV_SOFTIRQ_CORE1_SET_BITS;
        while (embrHalAtomicLoadU32Acq(&s_alarms[1]) != round)
        {
        }
    }
    embrExampleRequire(s_softs[1] == 100U, "a software interrupt is lost");
    embrExampleRequire(
        s_softs[0] == 0U && s_alarms[0] == 0U, "an interrupt of the other core"
    );
    embrExampleRequire(
        riscv_timer_get_mtimecmp() == UINT64_MAX, "the other core's timer"
    );
    // And the first core's own.
    sio_hw->riscv_softirq = SIO_RISCV_SOFTIRQ_CORE0_SET_BITS;
    while (embrHalAtomicLoadU32Acq(&s_alarms[0]) != 1U)
    {
    }
    embrExampleRequire(
        s_softs[1] == 100U && s_alarms[1] == 100U,
        "an interrupt of the first core"
    );
}

/**
 * @brief Sets the timer of the core that it runs on. The SDK's name for the handler: the vector
 *        table holds a jump to it, which only reaches what is in RAM too.
 */
// NOLINTNEXTLINE(readability-identifier-naming)
void __attribute__((interrupt("machine")))
__not_in_flash_func(isr_riscv_machine_soft_irq)
(
    void
)
{
    const uint32_t core   = get_core_num();
    sio_hw->riscv_softirq = core == 0U ? SIO_RISCV_SOFTIRQ_CORE0_CLR_BITS
                                       : SIO_RISCV_SOFTIRQ_CORE1_CLR_BITS;
    s_softs[core]         = s_softs[core] + 1U;
    riscv_timer_set_mtimecmp(riscv_timer_get_mtime() + 20U);
}

static void
s_onAlarm
(
    void
)
{
    const uint32_t core = get_core_num();
    riscv_timer_set_mtimecmp(UINT64_MAX);
    embrHalAtomicStoreU32Rel(&s_alarms[core], s_alarms[core] + 1U);
}
#endif
