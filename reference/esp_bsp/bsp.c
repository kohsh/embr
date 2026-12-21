/**
 * @file bsp.c
 * @ingroup embr_reference_esp_board
 * @brief The ESP reference boards' Embr Boot BSP and boot configuration,
 *        shared by the 2nd-stage bootloader and the update-mode app.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/port/espidf/bootloader.h>
#include <embr/reference/common/test_key.h>
#include <embr/reference/esp/board.h>
#include <embr/reference/esp/bsp.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Private Variables =================================================== */

/** The test signing key's public half. */
static const uint8_t kTestPublicKey[EMBR_BOOT_IMAGE_PUBLIC_KEY_SIZE] =
    EMBR_REF_TEST_PUBLIC_KEY;

/* ==== Public Function Implementations ===================================== */

const embrBootBsp_t *
embrRefEspBsp
(
    void
)
{
    static embrBootBsp_t bsp;
    if (bsp.pLayout == NULL)
    {
        bsp = (embrBootBsp_t){
            .pLayout = embrRefEspBoardLayout(),
            .clock   = {.cpuHz = 0U},
            /* The BOOT strapping button, active low. */
            .button = {.pin = {EMBR_REF_BUTTON_PIN}, .bActiveLow = true},
            .usb    = {.irqLevel = 1U},
        };
    }
    return &bsp;
}

const embrBootBsp_t *
embrBootEspidfConfigure
(
    embrBootConfig_t *pConfig
)
{
    const embrBootBsp_t *pBsp = embrRefEspBsp();
    embrBootConfigDefaults(pConfig, pBsp->pLayout);
    pConfig->boardId     = EMBR_REF_BOARD_ID;
    pConfig->bRequireBor = false;
    pConfig->keyCount    = 1U;
    pConfig->keyIds[0]   = EMBR_REF_TEST_KEY_ID;
    (void)memcpy(pConfig->publicKeys[0], kTestPublicKey, sizeof kTestPublicKey);
    return pBsp;
}
