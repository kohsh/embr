/**
 * @file gpio_irq.h
 * @brief A callback when a pin changes.
 *
 * Callbacks run in an interrupt: keep them short. They may use whatever says that it
 * may be called from an interrupt, and may enable and disable pins, also their own.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Which changes call back. @since hal 3.0.0 */
typedef enum embrHalGpioEdge
{
    EMBR_HAL_GPIO_EDGE_RISING  = 1U,
    EMBR_HAL_GPIO_EDGE_FALLING = 2U,
    EMBR_HAL_GPIO_EDGE_BOTH    = 3U,
} embrHalGpioEdge_t;

/** @brief Called from the interrupt when the pin has changed. @since hal 3.0.0 */
typedef void (*embrHalGpioIrqFn_t)(void *pCtx);

/** @brief What to call, and when. @since hal 3.0.0 */
typedef struct embrHalGpioIrqConfig
{
    embrHalGpioEdge_t edge;
    /**
     * The interrupt's priority, 0 (most urgent) to 15. Pins share interrupts, on
     * most chips all of them; the first one enabled decides for those it shares with.
     */
    uint32_t           irqPrio;
    embrHalGpioIrqFn_t callback;
    void              *pCtx;
} embrHalGpioIrqConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Calls back on every change of the pin that @p pCfg asks for, from now on.
 *        Changes that come faster than the callback returns may be reported as one.
 *        On a chip with two cores it runs on the one that calls this.
 * @param pObj A pin from embrHalGpioCreate(). It must stay in place while enabled.
 * @param pCfg What to call, and when; copied.
 * @return #EMBR_HAL_BUSY if the pin has a callback already, or on STM32 if a pin with
 *         the same number on another port has: they share a line.
 * @since hal 3.0.0
 */
embrHalStatus_t embrHalGpioIrqEnable(
    embrHalGpioObj_t             *pObj,
    const embrHalGpioIrqConfig_t *pCfg
);

/**
 * @brief Takes the callback away. When this returns it isn't running and won't again:
 *        if it is running on the other core, this waits for its end. Called from the
 *        callback itself, or from an interrupt that interrupted it, it doesn't wait.
 * @since hal 3.0.0
 */
void embrHalGpioIrqDisable(embrHalGpioObj_t *pObj);

/**
 * @brief On STM32, for the vector table: the interrupt of every EXTI line in use,
 *        `EXTI0_IRQHandler` to `EXTI15_10_IRQHandler`.
 * @since hal 3.0.0
 */
void embrHalGpioIrqHandler(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
