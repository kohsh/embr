/**
 * @file gpio_irq_check.h
 * @brief The checks that embrHalGpioIrqEnable() makes on every chip.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio_irq.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>

/* ==== Inline Functions ==================================================== */

/** @brief True if the pin was created and there is something to call. */
static inline bool
embrHalGpioIrqConfigIsValid(
    const embrHalGpioObj_t       *pObj,
    const embrHalGpioIrqConfig_t *pCfg
)
{
    return pObj != NULL && pObj->iface.pCtx != NULL && pCfg != NULL &&
           pCfg->callback != NULL &&
           ((uint32_t)pCfg->edge & (uint32_t)EMBR_HAL_GPIO_EDGE_BOTH) != 0U &&
           (uint32_t)pCfg->edge <= (uint32_t)EMBR_HAL_GPIO_EDGE_BOTH;
}
