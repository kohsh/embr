/**
 * @file bsp.c
 * @ingroup embr_reference_esp32p4_board
 * @brief The ESP32-P4 reference board's Embr Boot BSP and boot
 *        configuration, shared by the 2nd-stage bootloader and the
 *        update-mode app.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/port/espidf/bootloader.h>
#include <embr/reference/esp32p4/board.h>
#include <embr/reference/esp32p4/bsp.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Private Macros ====================================================== */

#define REF_TEST_KEY_ID 0U

/* ==== Private Variables =================================================== */

/** The test signing key's public half (src/boot/tests/keys). */
static const uint8_t kTestPublicKey[EMBR_BOOT_IMAGE_PUBLIC_KEY_SIZE] = {
    0xed, 0x54, 0xa5, 0x9f, 0xb1, 0xac, 0x3a, 0x51, 0x23, 0x93, 0x51,
    0x36, 0x29, 0x41, 0xb8, 0x68, 0xe8, 0x5a, 0x60, 0xe3, 0xd7, 0xb2,
    0x48, 0x5d, 0x82, 0x88, 0x21, 0xdc, 0x7a, 0x69, 0xc2, 0x79,
};

/* ==== Public Function Implementations ===================================== */

const embrBootBsp_t *
embrRefEsp32p4Bsp
(
    void
)
{
    static embrBootBsp_t bsp;
    if (bsp.pLayout == NULL)
    {
        bsp = (embrBootBsp_t){
            .pLayout = embrRefEsp32p4BoardLayout(),
            .clock   = {.cpuHz = 0U},
            /* The BOOT strapping button (GPIO35, active low). */
            .button = {.pin = {35U}, .bActiveLow = true},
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
    const embrBootBsp_t *pBsp = embrRefEsp32p4Bsp();
    embrBootConfigDefaults(pConfig, pBsp->pLayout);
    pConfig->boardId     = EMBR_REF_BOARD_ID;
    pConfig->bRequireBor = false;
    pConfig->keyCount    = 1U;
    pConfig->keyIds[0]   = REF_TEST_KEY_ID;
    (void)memcpy(pConfig->publicKeys[0], kTestPublicKey, sizeof kTestPublicKey);
    return pBsp;
}
