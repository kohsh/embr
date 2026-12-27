/**
 * @file sleep_hold.c
 * @brief The variables of `sleep_hold.h`. A file of its own, as every transfer needs them
 *        and few programs need the rest of `power.c`.
 */

/* ==== Application Includes ================================================ */
#include "sleep_hold.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Global Variables ==================================================== */

volatile uint32_t          embrHalSleepClockHolds = 0U;
volatile uint32_t          embrHalSleepPowerHolds = 0U;
const embrHalSleepClock_t *embrHalSleepClock      = NULL;
bool                       embrHalSleepWatchdogOn = false;
