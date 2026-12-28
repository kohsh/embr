/**
 * @file port.h
 * @brief What differs between FreeRTOS and ESP-IDF's FreeRTOS, for the sources that both
 *        backends share.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "../common/ticks.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== System Includes ===================================================== */
#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#else
#include <FreeRTOS.h>
#include <task.h>
#endif

/* ==== Function Prototypes ================================================= */

/** @brief Whether an interrupt runs on this core. */
bool embrOsPortIsInInterrupt(void);

/** @brief Milliseconds since the start, in 64 bits. From anywhere. */
uint64_t embrOsPortNowMs(void);

/** @brief Starts the scheduler; only returns if it couldn't, or runs already. */
void embrOsPortRun(void);

/** @brief Makes a task in the caller's memory; @p core as in `embrOsTaskConfig_t`. */
TaskHandle_t embrOsPortCreateTask(
    TaskFunction_t entry,
    const char    *pName,
    size_t         stackBytes,
    void          *pArg,
    UBaseType_t    priority,
    void          *pStack,
    StaticTask_t  *pTcb,
    uint8_t        core
);

/**
 * @brief Before a call of the kernel from a task or the program's start: what
 *        embrOsPortAfterCall() needs.
 */
uint32_t embrOsPortBeforeCall(void);

/**
 * @brief Before its scheduler runs, FreeRTOS leaves interrupts off after each call, until it
 *        does. This puts them back, or the tick would stand still between the first task that
 *        a program makes and embrOsKernelRun().
 */
void embrOsPortAfterCall(uint32_t before);

/* ==== Inline Functions ==================================================== */

/** @brief In an interrupt: switches to the woken task when it is over. Before the kernel runs
 *         there is nothing to switch from, and asking for it would crash. */
static inline void
embrOsPortSwitch(
    BaseType_t woken
)
{
#if !defined(ESP_PLATFORM) && configNUMBER_OF_CORES > 1
    // Asking FreeRTOS whether it runs is for tasks only here: it takes the kernel's lock, and
    // on giving it back switches at once, in the middle of the interrupt. There is no need to:
    // before it runs, nobody waits, and so nobody is woken.
    portYIELD_FROM_ISR(woken);
#else
    if (woken != pdFALSE &&
        xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        portYIELD_FROM_ISR(woken);
    }
#endif
}

/** @brief A timeout in ticks, never too short; `EMBR_OS_WAIT_FOREVER` is for ever. */
static inline TickType_t
embrOsPortTicks(
    uint32_t ms
)
{
    return ms == UINT32_MAX
               ? portMAX_DELAY
               : embrOsTicksForWait(ms, configTICK_RATE_HZ, portMAX_DELAY - 1U);
}
