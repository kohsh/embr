/**
 * @file irq_port.h
 * @brief What the code that interrupts and tasks share needs from a chip.
 *
 * `irq_slot.c` and `timer_queue.c` have no vendor code, so the host tests run
 * exactly what the chips run (`src/hal/tests/`).
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/** @brief A lock against interrupts and the other core, held for a few instructions. */
typedef struct embrHalIrqPort
{
    /** Keeps this core's interrupts and the other core out; nests by its result. */
    uint32_t (*lock)(void); // NOLINT(modernize-redundant-void-arg): C
    void (*unlock)(uint32_t state);
    /** Which core this is, from 0. */
    uint32_t (*core)(void); // NOLINT(modernize-redundant-void-arg): C
} embrHalIrqPort_t;
