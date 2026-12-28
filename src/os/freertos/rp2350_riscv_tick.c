/**
 * @file rp2350_riscv_tick.c
 * @ingroup embr_os
 * @brief The FreeRTOS tick on RP2350 Hazard3 (`RP2350_RISC-V` port),
 *        replacing the port's weak `vPortSetupTimerInterrupt()`.
 *
 * The community `RP2350_RISC-V` port's assembly tick handler
 * (`freertos_risc_v_mtimer_interrupt_handler`) loses the result of
 * `xTaskIncrementTick()`: it reloads `a0` from the value
 * `callTaskEnterCriticalFromISR()` returned (always 0) and leaves the
 * critical section before testing it. On one core the tick then never
 * switches context; on two, what `a0` holds has nothing to do with the
 * result. Tasks a tick wakes
 * stay ready while the idle task keeps running, and nothing that waits with a
 * timeout or delays ever resumes. This file sets the same SIO machine timer
 * up as the port does, but with an interrupt handler that switches context
 * when the tick asks for it. The handler runs inside the port's external
 * interrupt dispatcher (`freertos_risc_v_interrupt_handler`), which saves the
 * interrupted task's context and restores `pxCurrentTCB`'s on exit, exactly
 * as for the port's own handler.
 *
 * Built only for `EMBR_FREERTOS_PORT=RP2350_RISC-V`; the linker is told to
 * keep this object (`embrOsFreertosRp2350RiscvTickAnchor`) so its strong
 * definition replaces the port's weak one. Module-scoped state is the tick's
 * next compare value and its increment, owned by the one tick interrupt.
 */

/* ==== System Includes ===================================================== */
#include <FreeRTOS.h>
#include <task.h>

#include <hardware/clocks.h>
#include <hardware/irq.h>
#include <hardware/riscv_platform_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Public Function Declarations ======================================== */

/** @brief Kept by the linker so the strong tick setup below is linked. */
extern const uint8_t embrOsFreertosRp2350RiscvTickAnchor;

/** @brief FreeRTOS hook: start the tick interrupt (replaces the weak one). */
void vPortSetupTimerInterrupt(void);

/** @brief For `embr::os_hal`'s sleep: no more ticks. False if one is due already. */
bool embrOsFreertosRiscvTickStop(void);

/** @brief After a stop: as if nothing had been. */
void embrOsFreertosRiscvTickResume(void);

/** @brief The next one comes after @p usToNext, and then they follow as before. */
void embrOsFreertosRiscvTickStart(uint32_t usToNext);

/** @brief Microseconds, for `portGET_RUN_TIME_COUNTER_VALUE()`, as on Arm (port.c). */
uint64_t embrOsFreertosRunTime(void);

/* ==== Private Variables =================================================== */

const uint8_t embrOsFreertosRp2350RiscvTickAnchor = 0U;

static uint64_t s_nextCompare;
static uint64_t s_ticksPerTick;

/* ==== Forward Declarations ================================================ */

static void s_tickIrq(void);

/* ==== Public Function Implementations ===================================== */

void
vPortSetupTimerInterrupt
(
    void
)
{
    /* As the port: MTIME at clk_sys, one compare per tick period. */
    riscv_timer_set_fullspeed(true);
    s_ticksPerTick =
        (uint64_t)clock_get_hz(clk_sys) / (uint64_t)configTICK_RATE_HZ;
    s_nextCompare = riscv_timer_get_mtime() + s_ticksPerTick;
    riscv_timer_set_mtimecmp(s_nextCompare);

    irq_set_exclusive_handler(SIO_IRQ_MTIMECMP, s_tickIrq);
    irq_set_enabled(SIO_IRQ_MTIMECMP, true);
}

bool
embrOsFreertosRiscvTickStop
(
    void
)
{
    irq_set_enabled(SIO_IRQ_MTIMECMP, false);
    if (riscv_timer_get_mtime() >= s_nextCompare)
    {
        irq_set_enabled(SIO_IRQ_MTIMECMP, true);
        return false;
    }
    riscv_timer_set_mtimecmp(
        UINT64_MAX
    ); // Or it would wake the core, enabled or not
    return true;
}

void
embrOsFreertosRiscvTickResume
(
    void
)
{
    riscv_timer_set_mtimecmp(s_nextCompare);
    irq_set_enabled(SIO_IRQ_MTIMECMP, true);
}

void
embrOsFreertosRiscvTickStart
(
    uint32_t usToNext
)
{
    s_nextCompare = riscv_timer_get_mtime() +
                    (((uint64_t)usToNext * clock_get_hz(clk_sys)) / 1000000U);
    riscv_timer_set_mtimecmp(s_nextCompare);
    irq_set_enabled(SIO_IRQ_MTIMECMP, true);
}

#if configNUMBER_OF_CORES == 1 /* port.c has the one for two. */
uint64_t
embrOsFreertosRunTime
(
    void
)
{
    return riscv_timer_get_mtime() / (clock_get_hz(clk_sys) / 1000000U);
}
#endif

/* ==== Static Function Implementations ===================================== */

static void
s_tickIrq
(
    void
)
{
    /* Writing the next compare value deasserts the timer interrupt. */
    s_nextCompare += s_ticksPerTick;
    riscv_timer_set_mtimecmp(s_nextCompare);

    /* Nothing on one core. On two, the other one may be in the kernel; if it
     * has to switch, the kernel rings its doorbell. */
    const UBaseType_t state   = taskENTER_CRITICAL_FROM_ISR();
    const BaseType_t  bSwitch = xTaskIncrementTick();
    taskEXIT_CRITICAL_FROM_ISR(state);
    portYIELD_FROM_ISR(bSwitch);
}
