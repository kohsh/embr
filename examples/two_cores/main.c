/**
 * @file main.c
 * @brief The Pico 2's second core, started with the SDK's own call: the mailbox between the
 *        two, a doorbell that interrupts the other one, and a number that both count up.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>

/* ==== System Includes ===================================================== */
#include <hardware/irq.h>
#include <hardware/sync.h>
#include <pico/multicore.h>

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

/* ==== Forward Declarations ================================================ */

static void s_core1(void);
static void s_onBell(void);
static void s_countUp(void);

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
