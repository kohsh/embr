/**
 * @file main.c
 * @ingroup embr_reference_bootloader
 * @brief The reference bootloader: Embr Boot on the reference board.
 *
 * The fast path decides at the reset clock, with nothing started but the
 * watchdog, the CRC unit and the button input, and jumps to the app from
 * there (plan §4.7). Update mode starts the clocks and USB, then feeds the
 * host's bytes to the session until it asks for a reset.
 *
 * A product's bootloader looks the same with its own BSP, identity, keys
 * and, if it has a panel, a status screen for embrBootPortHal().
 *
 * @defgroup embr_reference_bootloader Reference Bootloader (STM32F411)
 * @brief Embr Boot's core on the STM32F4 port (@ref embr_boot_port_stm32f4)
 * and the reference board's BSP, trusting the test signing key. All code but
 * the reset handler runs from RAM (bootloader.ld), so flash erases never
 * stall it.
 * @{
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/info_block.h>
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/core/bl_boot.h>
#include <embr/boot/core/bl_session.h>
#if defined(EMBR_REF_BOARD_STM32G474CE_WEACT)
#include <embr/boot/port/stm32g4/hal.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/lite/stm32g4/button.h>
#include <embr/lite/stm32g4/chip.h>
#include <embr/lite/stm32g4/clock.h>
#include <embr/lite/stm32g4/usb_cdc.h>
#include <embr/reference/weact_g474/board.h>
#include <embr/reference/weact_g474/bsp.h>
#include <embr/reference/weact_g474/usb_identity.h>
#define embrRefBoardBspFn() embrRefG4Bsp()
#elif defined(EMBR_REF_BOARD_RP2350_PICO2_ARM) ||                              \
    defined(EMBR_REF_BOARD_RP2350_PICO2_RISCV)
#include <embr/boot/port/rp2350/hal.h>
#include <embr/boot/port/rp2350/platform.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/reference/pico2/board.h>
#include <embr/reference/pico2/bsp.h>
#include <embr/reference/pico2/usb_identity.h>
#define embrRefBoardBspFn() embrRefPico2Bsp()
#else
#include <embr/boot/port/stm32f4/hal.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/lite/stm32f4/button.h>
#include <embr/lite/stm32f4/chip.h>
#include <embr/lite/stm32f4/clock.h>
#include <embr/lite/stm32f4/usb_cdc.h>
#include <embr/reference/blackpill/board.h>
#include <embr/reference/blackpill/bsp.h>
#include <embr/reference/blackpill/usb_identity.h>
#define embrRefBoardBspFn() embrRefBsp()
#endif

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Build Configuration ================================================= */

#ifndef EMBR_REF_BL_VERSION
#error "EMBR_REF_BL_VERSION must be defined by the build"
#endif
#ifndef EMBR_REF_BL_INFO_CRC
#error "EMBR_REF_BL_INFO_CRC must be defined by the build"
#endif
#ifndef EMBR_REF_BL_REQUIRE_BOR
#define EMBR_REF_BL_REQUIRE_BOR 1
#endif

/* ==== Private Macros ====================================================== */

/** @brief The watchdog timeout (plan §4.6: about 8 s nominal). */
#define BL_WATCHDOG_MS 8000U
/** @brief The test signing key's ID and public key (tests/bootloader/keys). */
#define BL_TEST_KEY_ID 0U

/* ==== Shared Memory ======================================================= */

/** @brief The mailbox, kept across resets (bootloader.ld: the top of RAM). */
__attribute__((
    section(".embr_boot_mailbox"),
    used
)) static embrBootMailbox_t s_mailbox;

/** @brief The info block at 0x08000200 (plan §5.4). */
__attribute__((section(".embr_boot_info_block"), used))
const embrBootInfoBlock_t gEmbrRefInfoBlock = {
    .magic             = EMBR_BOOT_INFO_BLOCK_MAGIC,
    .bootloaderVersion = EMBR_REF_BL_VERSION,
    .protocolVersion =
        (EMBR_BOOT_PROTOCOL_MAJOR << 16U) | EMBR_BOOT_PROTOCOL_MINOR,
    .capabilities = EMBR_BOOT_CAP_ED25519 | EMBR_BOOT_CAP_RESUME |
                    EMBR_BOOT_CAP_CONSENT | EMBR_BOOT_CAP_CRASH_REPORT,
    .boardId      = EMBR_REF_BOARD_ID,
    .reserved     = {0U, 0U},
    .crc          = EMBR_REF_BL_INFO_CRC,
};

/* ==== Private Variables =================================================== */

static embrBootConfig_t     s_config;
static embrBootBootResult_t s_boot;
static embrBootSession_t    s_session;
static const embrBootBsp_t *s_pBsp = NULL;
static const embrBootHal_t *s_pHal = NULL;

/** @brief Ed25519 public key of the test signing key. */
static const uint8_t kTestPublicKey[EMBR_BOOT_IMAGE_PUBLIC_KEY_SIZE] = {
    0xed, 0x54, 0xa5, 0x9f, 0xb1, 0xac, 0x3a, 0x51, 0x23, 0x93, 0x51,
    0x36, 0x29, 0x41, 0xb8, 0x68, 0xe8, 0x5a, 0x60, 0xe3, 0xd7, 0xb2,
    0x48, 0x5d, 0x82, 0x88, 0x21, 0xdc, 0x7a, 0x69, 0xc2, 0x79,
};

/* ==== Private Function Implementations ==================================== */

static void
blConfigure
(
    void
)
{
    embrBootConfigDefaults(&s_config, s_pBsp->pLayout);
    s_config.boardId           = EMBR_REF_BOARD_ID;
    s_config.bootloaderVersion = EMBR_REF_BL_VERSION;
    s_config.capabilities      = gEmbrRefInfoBlock.capabilities;
    s_config.bRequireBor       = (EMBR_REF_BL_REQUIRE_BOR != 0);
    s_config.keyCount          = 1U;
    s_config.keyIds[0]         = BL_TEST_KEY_ID;
    (void)memcpy(
        s_config.publicKeys[0], kTestPublicKey, sizeof(kTestPublicKey)
    );
    embrLiteChipUid(s_config.uid);
}

/** @brief Puts back what the fast path started, then starts the app. */
_Noreturn static void
blJumpToApp
(
    void
)
{
    embrLiteButtonRelease(&s_pBsp->button);
    embrLiteChipJump(
        EMBR_REF_APP_LOAD_ADDRESS, s_boot.stackPointer, s_boot.entry
    );
}

_Noreturn static void
blUpdateMode
(
    void
)
{
    static const embrLiteUsbIdentity_t kIdentity = {
        .vid           = EMBR_REF_USB_VID,
        .pid           = EMBR_REF_USB_PID,
        .bcdDevice     = EMBR_REF_USB_BCD_DEVICE,
        .pManufacturer = EMBR_REF_USB_MANUFACTURER_STR,
        .pProduct      = EMBR_REF_USB_PRODUCT_STR,
        .pSerialPrefix = EMBR_REF_USB_SERIAL_PREFIX_STR,
    };
    const bool bClocks = embrLiteClockInit(&s_pBsp->clock);
    if (!bClocks || !embrLiteUsbStart(&s_pBsp->usb, &kIdentity))
    {
        /* Without clocks or USB there is nothing to serve: let the watchdog
         * bring us round again (the mailbox counts the resets). */
        for (;;)
        {
        }
    }
    embrBootSessionInit(&s_session, s_pHal, &s_config, &s_mailbox, &s_boot);

    uint8_t rx[64];
    for (;;)
    {
        embrLiteChipWatchdogKick();
        const size_t n = embrLiteUsbRead(rx, sizeof(rx));
        if (n > 0U)
        {
            embrBootSessionFeed(&s_session, rx, n);
        }
        if (embrBootSessionPoll(&s_session) == EMBR_BOOT_SESSION_RESET)
        {
            /* Let the last reply leave before the bus goes away. */
            embrLiteClockDelayMs(20U);
            embrLiteUsbStop();
            embrLiteChipReset();
        }
    }
}

/* ==== Entry Point ========================================================= */

int main(void);

int
main
(
    void
)
{
    embrLiteChipWatchdogStart(BL_WATCHDOG_MS);
    embrLiteChipVectorsToRam(EMBR_REF_FLASH_BASE);
    embrLiteClockStartAtReset();

    s_pBsp = embrRefBoardBspFn();
    s_pHal = embrBootPortHal(s_pBsp, NULL);
    blConfigure();
    embrBootMailboxOnReset(&s_mailbox, embrLiteChipTakeResetCause());
    embrLiteButtonInit(&s_pBsp->button);
    const bool bHeld = embrBootButtonHeld(s_pHal, &s_config);
    embrBootBoot(s_pHal, &s_config, &s_mailbox, bHeld, &s_boot);

    if (s_boot.action == EMBR_BOOT_BOOT_JUMP)
    {
        blJumpToApp();
    }
    blUpdateMode();
}

/** @} */
