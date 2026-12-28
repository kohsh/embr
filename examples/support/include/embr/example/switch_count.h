/**
 * @file switch_count.h
 * @brief The smallest recorder there is, for EMBR_OS_TRACE_HEADER: it counts how often the
 *        kernel starts another task. FreeRTOSConfig.h includes it, also into the kernel.
 */

#pragma once

#include <stdint.h>

/** @brief Defined by the example. Written by the kernel, with its interrupts off. */
extern volatile uint32_t embrExampleSwitches;

#define traceTASK_SWITCHED_IN() (embrExampleSwitches = embrExampleSwitches + 1U)
