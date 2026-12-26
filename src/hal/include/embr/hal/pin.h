/**
 * @file pin.h
 * @brief A pin, as one value that the chip's backend understands.
 *
 * Chips that number their pins (RP2350, ESP32) use #EMBR_HAL_PIN. Chips with
 * ports have a macro of their own (`<embr/hal/stm32/pin.h>`), which also carries
 * the pin's alternate function where a peripheral needs one. Code above the HAL
 * passes pins on and never looks inside.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief A pin of the chip, or #EMBR_HAL_PIN_NONE. @since hal 3.0.0 */
typedef uint32_t embrHalPin_t;

/* ==== Defines ============================================================= */

/** @brief No pin: a signal that isn't wired. Zero, so unset fields mean it. @since hal 3.0.0 */
#define EMBR_HAL_PIN_NONE ((embrHalPin_t)0U)

/** @brief Pin @p number on a chip that numbers its pins. @since hal 3.0.0 */
#define EMBR_HAL_PIN(number) EMBR_HAL_PIN_MAKE(0U, (number), 0U)

/**
 * @brief For the backends' own macros: pin @p number of @p port with alternate
 *        function @p function, each 0 to 255.
 * @since hal 3.0.0
 */
#define EMBR_HAL_PIN_MAKE(port, number, function)                              \
    ((embrHalPin_t)(0x80000000UL | (((uint32_t)(function) & 0xFFUL) << 16U) |  \
                    (((uint32_t)(port) & 0xFFUL) << 8U) |                      \
                    ((uint32_t)(number) & 0xFFUL)))

/* ==== Inline Functions ==================================================== */

/** @brief Whether @p pin is one, and not #EMBR_HAL_PIN_NONE. @since hal 3.0.0 */
static inline bool
embrHalPinIsWired(
    embrHalPin_t pin
)
{
    return (pin & 0x80000000UL) != 0U;
}

/** @brief For backends: the pin's number, within its port if there are ports. @since hal 3.0.0 */
static inline uint8_t
embrHalPinNumber(
    embrHalPin_t pin
)
{
    return (uint8_t)(pin & 0xFFUL);
}

/** @brief For backends: the pin's port. @since hal 3.0.0 */
static inline uint8_t
embrHalPinPort(
    embrHalPin_t pin
)
{
    return (uint8_t)((pin >> 8U) & 0xFFUL);
}

/** @brief For backends: the pin's alternate function. @since hal 3.0.0 */
static inline uint8_t
embrHalPinFunction(
    embrHalPin_t pin
)
{
    return (uint8_t)((pin >> 16U) & 0xFFUL);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
