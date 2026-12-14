/**
 * @file faults.c
 * @ingroup embr_board_stm32f411ce_blackpill
 * @brief The Cortex-M fault handlers, replacing the start-up file's weak
 *        ones: each calls the product's fault hook, if it set one, then
 *        stops the core where a debugger can find it.
 */

/* ==== Application Includes ================================================ */

#include <embr/board/stm32f411ce_blackpill/board.h>

/* ==== Standard Library Includes =========================================== */

#include <stddef.h>

/* ==== Private Macros ====================================================== */

/** @brief The Configurable Fault Status Register (ARMv7-M, SCB->CFSR). */
#define FAULT_CFSR (*(const volatile uint32_t *)0xE000ED28UL)

/* ==== Private Variables =================================================== */

static embrBoardBlackPillFaultHook_t s_faultHook = NULL;

/* ==== Private Function Implementations ==================================== */

/** @brief Calls the hook with the fault status, then stops. */
static void
faultStop
(
    void
)
{
    if (s_faultHook != NULL)
    {
        s_faultHook(FAULT_CFSR);
    }
    for (;;)
    {
    }
}

/* ==== Public Function Implementations ===================================== */

void
embrBoardBlackPillSetFaultHook
(
    embrBoardBlackPillFaultHook_t hook
)
{
    s_faultHook = hook;
}

/* ==== Interrupt Handlers ================================================== */

// The handler names are the vector table's.
// NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage)
void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void DebugMon_Handler(void);

void
NMI_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
HardFault_Handler
(
    void
)
{
    faultStop();
}

void
MemManage_Handler
(
    void
)
{
    faultStop();
}

void
BusFault_Handler
(
    void
)
{
    faultStop();
}

void
UsageFault_Handler
(
    void
)
{
    faultStop();
}

void
DebugMon_Handler
(
    void
)
{
}
// NOLINTEND(readability-identifier-naming,misc-use-internal-linkage)
