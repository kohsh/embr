/**
 * @file faults.c
 * @ingroup embr_board_stm32f411ce_blackpill
 * @brief The Cortex-M fault handlers, replacing the start-up file's weak
 *        ones: each stops the core where a debugger can find it.
 */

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
    for (;;)
    {
    }
}

void
MemManage_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
BusFault_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
UsageFault_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
DebugMon_Handler
(
    void
)
{
}
// NOLINTEND(readability-identifier-naming,misc-use-internal-linkage)
