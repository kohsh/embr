/**
 * @file faults.c
 * @ingroup embr_board_rp2350_pico2
 * @brief RP2350 ARM Cortex-M33 and Hazard3 RISC-V fault/trap handlers.
 */

/* ==== Application Includes ================================================ */
#include <embr/board/rp2350_pico2/board.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Private Macros ====================================================== */

#define EMBR_FAULT_RAM __attribute__((section(".time_critical.embr_fault")))

#if !defined(__riscv)
/** @brief Configurable Fault Status Register (ARMv8-M, SCB->CFSR). */
#define FAULT_CFSR (*(const volatile uint32_t *)0xE000ED28UL)
#endif

/* ==== Private Variables =================================================== */

static embrBoardPico2FaultHook_t s_faultHook = NULL;

/* ==== Private Function Implementations ==================================== */

static void EMBR_FAULT_RAM
faultStop
(
    uint32_t status
)
{
    if (s_faultHook != NULL)
    {
        s_faultHook(status);
    }
    for (;;)
    {
    }
}

/* ==== Public Function Implementations ===================================== */

void
embrBoardPico2SetFaultHook
(
    embrBoardPico2FaultHook_t hook
)
{
    s_faultHook = hook;
}

/* ==== Interrupt / Exception Handlers ====================================== */

// The handler names match Pico SDK's startup vector / trap table.
// NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage)
#if defined(__riscv)
void isr_riscv_machine_exception(void);

/* Kept in SRAM (.time_critical) because __vectors lives in RAM (.data) and
 * crt0_riscv.S jumps via JAL (+/- 1 MiB range). */
void EMBR_FAULT_RAM
isr_riscv_machine_exception
(
    void
)
{
    uint32_t mcause = 0U;
    __asm volatile("csrr %0, mcause" : "=r"(mcause));
    faultStop(mcause);
}
#else
void isr_hardfault(void);
void isr_memmanage(void);
void isr_busfault(void);
void isr_usagefault(void);

void
isr_hardfault
(
    void
)
{
    faultStop(FAULT_CFSR);
}

void
isr_memmanage
(
    void
)
{
    faultStop(FAULT_CFSR);
}

void
isr_busfault
(
    void
)
{
    faultStop(FAULT_CFSR);
}

void
isr_usagefault
(
    void
)
{
    faultStop(FAULT_CFSR);
}
#endif
// NOLINTEND(readability-identifier-naming,misc-use-internal-linkage)
