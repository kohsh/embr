/**
 * @file button.c
 * @ingroup embr_lite_stm32g4
 * @brief The update button on a GPIO input.
 */

/* ==== Application Includes ================================================ */
#include <embr/lite/stm32g4/button.h>
#include <embr/lite/stm32g4/pin.h>

/* ==== Public Function Implementations ===================================== */

void
embrLiteButtonInit
(
    const embrLiteButton_t *pButton
)
{
    embrLitePinInput(pButton->pin, pButton->bActiveLow);
}

bool
embrLiteButtonDown
(
    const embrLiteButton_t *pButton
)
{
    return embrLitePinRead(pButton->pin) != pButton->bActiveLow;
}

void
embrLiteButtonRelease
(
    const embrLiteButton_t *pButton
)
{
    embrLitePinRelease(pButton->pin);
}
