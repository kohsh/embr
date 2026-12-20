/**
 * @file main_espidf.c
 * @ingroup embr_reference_boot_test_app
 * @brief The bootloader test apps (main.c's five kinds) as ESP-IDF apps on
 *        the ESP reference boards (ESP32-P4, ESP32-S3): the slot is read
 *        through the flash driver, the mailbox lives in the bootloader's
 *        RTC handoff, a crash is an illegal instruction that ESP-IDF's panic
 *        handler reports (and embr::boot_app_espidf records in the mailbox),
 *        and HANG stops feeding the RTC watchdog.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/image/image_header.h>
#include <embr/boot/port/espidf/hal.h>
#include <embr/boot/port/espidf/handoff.h>
#include <embr/boot/port/espidf/platform.h>
#if defined(EMBR_REF_BOARD_ESP32S3_FEATHER)
#include <embr/reference/esp32s3/board.h>
#include <embr/reference/esp32s3/bsp.h>
#define embrRefEspBsp embrRefEsp32s3Bsp
#else
#include <embr/reference/esp32p4/board.h>
#include <embr/reference/esp32p4/bsp.h>
#define embrRefEspBsp embrRefEsp32p4Bsp
#endif

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Build Configuration ================================================= */

#define TEST_APP_GOOD 1
#define TEST_APP_NUSB 2
#define TEST_APP_HANG 3
#define TEST_APP_CRSH 4
#define TEST_APP_LATE 5

#ifndef EMBR_TEST_APP_KIND
#error "EMBR_TEST_APP_KIND must be defined by the build"
#endif

#if EMBR_TEST_APP_KIND == TEST_APP_GOOD
#define TEST_APP_NAME       "GOOD"
#define TEST_APP_USB        1
#define TEST_APP_CONFIRM_MS 500U
#define TEST_APP_CLEARS     1
#elif EMBR_TEST_APP_KIND == TEST_APP_NUSB
#define TEST_APP_NAME       "NUSB"
#define TEST_APP_CONFIRM_MS 500U
#define TEST_APP_CLEARS     1
#elif EMBR_TEST_APP_KIND == TEST_APP_HANG
#define TEST_APP_NAME "HANG"
#elif EMBR_TEST_APP_KIND == TEST_APP_CRSH
#define TEST_APP_NAME     "CRSH"
#define TEST_APP_CRASH_MS 100U
#elif EMBR_TEST_APP_KIND == TEST_APP_LATE
#define TEST_APP_NAME       "LATE"
#define TEST_APP_CONFIRM_MS 50U
#define TEST_APP_CLEARS     0
#define TEST_APP_CRASH_MS   100U
#else
#error "unknown EMBR_TEST_APP_KIND"
#endif

#ifndef TEST_APP_USB
#define TEST_APP_USB 0
#endif

/* ==== Private Function Implementations ==================================== */

#if defined(TEST_APP_CONFIRM_MS) || TEST_APP_USB
static embrBootMailbox_t *
appMailbox
(
    void
)
{
    return &embrBootEspidfHandoff()->mailbox;
}

static void
appMailboxUpdate
(
    void (*pChange)(embrBootMailbox_t *pMailbox)
)
{
    embrBootMailbox_t *pMailbox = appMailbox();
    if (!embrBootMailboxIsValid(pMailbox))
    {
        embrBootMailboxReset(pMailbox);
    }
    pChange(pMailbox);
    embrBootMailboxSeal(pMailbox);
}

static uint32_t
appReadWord
(
    uint32_t address
)
{
    uint8_t bytes[4] = {0U, 0U, 0U, 0U};
    (void)embrLiteChipFlashRead(address, bytes, sizeof bytes);
    return embrBootImageReadU32(bytes);
}

static uint32_t
appConfirmedAddress
(
    void
)
{
    const embrBootLayout_t *pLayout = embrRefEspBsp()->pLayout;
    return pLayout->stateAddress +
           embrBootSlotStateOffset(
               EMBR_BOOT_STATE_IDX_CONFIRMED, pLayout->stateWordStride
           );
}

static bool
appConfirmed
(
    void
)
{
    return appReadWord(appConfirmedAddress()) == EMBR_BOOT_SLOT_SET_CONFIRMED;
}
#endif

#ifdef TEST_APP_CONFIRM_MS
static void
appMailboxOnConfirm
(
    embrBootMailbox_t *pMailbox
)
{
    if (TEST_APP_CLEARS != 0)
    {
        pMailbox->crashCount = 0U;
    }
    pMailbox->requests &= ~EMBR_BOOT_MAILBOX_REQ_FIRST_BOOT_AFTER_UPDATE;
}

static void
appConfirm
(
    void
)
{
    if (!appConfirmed())
    {
        uint8_t buf[4];
        embrBootImageWriteU32(buf, EMBR_BOOT_SLOT_SET_CONFIRMED);
        (void)embrBootPortFlashProgram(
            embrRefEspBsp()->pLayout, appConfirmedAddress(), buf, sizeof buf
        );
    }
    appMailboxUpdate(appMailboxOnConfirm);
}
#endif

#if TEST_APP_USB
static void
appMailboxRequestBootloader
(
    embrBootMailbox_t *pMailbox
)
{
    pMailbox->requests |= EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER;
}

static size_t
appPutText
(
    char       *pLine,
    size_t      pos,
    const char *pText
)
{
    while (*pText != '\0')
    {
        pLine[pos++] = *pText++;
    }
    return pos;
}

static size_t
appPutHex
(
    char    *pLine,
    size_t   pos,
    uint32_t value
)
{
    static const char kDigits[] = "0123456789abcdef";
    for (uint32_t shift = 32U; shift > 0U; shift -= 4U)
    {
        pLine[pos++] = kDigits[(value >> (shift - 4U)) & 0xFU];
    }
    return pos;
}

static size_t
appPutDecimal
(
    char    *pLine,
    size_t   pos,
    uint32_t value
)
{
    char   digits[10];
    size_t count = 0U;
    do
    {
        digits[count++]  = (char)('0' + (value % 10U));
        value           /= 10U;
    } while (value != 0U);
    while (count > 0U)
    {
        pLine[pos++] = digits[--count];
    }
    return pos;
}

static void
appReport
(
    void
)
{
    const embrBootMailbox_t *pMailbox = appMailbox();
    char                     line[80];
    size_t pos = appPutText(line, 0U, "kind=" TEST_APP_NAME " version=");
    pos        = appPutHex(
        line, pos,
        appReadWord(EMBR_REF_SLOT_ADDRESS + EMBR_BOOT_IMAGE_OFF_VERSION)
    );
    pos =
        appPutText(line, pos, appConfirmed() ? " confirmed=1" : " confirmed=0");
    pos = appPutText(line, pos, " crashes=");
    pos = appPutDecimal(
        line, pos, embrBootMailboxIsValid(pMailbox) ? pMailbox->crashCount : 0U
    );
    pos = appPutText(line, pos, "\n");
    (void)embrLiteUsbWrite((const uint8_t *)line, pos);
}
#endif

#if !TEST_APP_USB &&                                                           \
    (defined(TEST_APP_CONFIRM_MS) || defined(TEST_APP_CRASH_MS))
static void
appWaitMs
(
    uint32_t ms
)
{
    const uint32_t start = embrLiteClockNowMs();
    while ((uint32_t)(embrLiteClockNowMs() - start) < ms)
    {
        embrLiteChipWatchdogKick();
    }
}
#endif

/* ==== Entry Point ========================================================= */

void app_main(void);

void
app_main
(
    void
)
{
    embrLiteChipWatchdogKick();
#if TEST_APP_USB
    static const embrLiteUsbIdentity_t kIdentity = {
        .vid           = 0x0483U,
        .pid           = 0x5740U,
        .bcdDevice     = 0x0200U,
        .pManufacturer = "Embr",
        .pProduct      = "Embr Test App",
        .pSerialPrefix = "VXT-",
    };
    const embrBootBsp_t *pBsp = embrRefEspBsp();
    if (!embrLiteClockInit(&pBsp->clock) ||
        !embrLiteUsbStart(&pBsp->usb, &kIdentity))
    {
        embrLiteChipReset();
    }
    const uint32_t start = embrLiteClockNowMs();
    bool           bDone = false;
    for (;;)
    {
        embrLiteChipWatchdogKick();
        if (!bDone &&
            ((uint32_t)(embrLiteClockNowMs() - start) >= TEST_APP_CONFIRM_MS))
        {
            appConfirm();
            bDone = true;
        }
        uint8_t rx[16];
        if (embrLiteUsbRead(rx, sizeof(rx)) > 0U)
        {
            appReport();
        }
        if (embrLiteUsbTakeTouch())
        {
            appMailboxUpdate(appMailboxRequestBootloader);
            embrLiteUsbStop();
            embrLiteChipReset();
        }
    }
#else
#ifdef TEST_APP_CONFIRM_MS
    appWaitMs(TEST_APP_CONFIRM_MS);
    appConfirm();
#endif
#ifdef TEST_APP_CRASH_MS
    appWaitMs(TEST_APP_CRASH_MS);
    /* An illegal instruction: ESP-IDF's panic handler, recorded in the
     * mailbox by embr::boot_app_espidf, then a restart. */
#if defined(__XTENSA__)
    __asm volatile("ill");
#else
    __asm volatile("unimp");
#endif
#endif
    /* HANG never feeds the watchdog again. */
    for (;;)
    {
#if EMBR_TEST_APP_KIND != TEST_APP_HANG
        embrLiteChipWatchdogKick();
#endif
    }
#endif
}
