/**
 * @file irq/retained.h
 * @brief What a chip provides for `embr/hal/retained.h`: words that outlive a reset.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/** @brief The words, of which the shared code uses two for itself. */
typedef struct embrHalRetainedPort
{
    uint32_t count;
    uint32_t (*read)(uint32_t index);
    void (*write)(uint32_t index, uint32_t value);
} embrHalRetainedPort_t;

/* ==== Global Variables ==================================================== */

/** @brief The chip's, in its own file. */
extern const embrHalRetainedPort_t embrHalChipRetainedPort;
