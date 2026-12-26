/**
 * @file example.c
 * @brief The console, the LED and the verdict, for every board.
 */

/* ==== Application Includes ================================================ */
#include <embr/example/example.h>

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Static Variables ==================================================== */

static embrHalGpioObj_t s_led;
static bool             s_bLedActiveLow = false;

/* ==== Forward Declarations ================================================ */

static void           s_write(const char *pText);
static _Noreturn void s_stop(void);

/* ==== Function Implementations ============================================ */

void
embrExampleInit
(
    const char *pName
)
{
    if (!embrExampleBoardStart() || !embrExampleBoardConsoleInit())
    {
        s_stop();
    }
    s_write("\r\n=== ");
    s_write(pName);
    embrExamplePrint(" ===");
}

void
embrExamplePrint
(
    const char *pText
)
{
    s_write(pText);
    s_write("\r\n");
}

void
embrExamplePrintValue
(
    const char *pLabel,
    uint32_t    value
)
{
    char   digits[11];
    size_t at  = sizeof digits - 1U;
    digits[at] = '\0';
    do
    {
        digits[--at]  = (char)('0' + (char)(value % 10U));
        value        /= 10U;
    } while (value != 0U);
    s_write(pLabel);
    s_write(": ");
    embrExamplePrint(&digits[at]);
}

void
embrExampleRequire
(
    bool        bOk,
    const char *pReason
)
{
    if (!bOk)
    {
        s_write("FAIL: ");
        embrExamplePrint(pReason);
        s_stop();
    }
}

_Noreturn void
embrExamplePass
(
    void
)
{
    embrExamplePrint("PASS");
    s_stop();
}

void
embrExampleLedInit
(
    void
)
{
    const embrHalGpioConfig_t *pCfg = embrExampleBoardLed(&s_bLedActiveLow);
    embrExampleRequire(embrHalGpioCreate(&s_led, pCfg), "no LED");
    embrExampleLedSet(false);
}

void
embrExampleLedSet
(
    bool bOn
)
{
    embrHalGpioWrite(&s_led.iface, bOn != s_bLedActiveLow);
}

/* ==== Static Function Implementations ===================================== */

static void
s_write
(
    const char *pText
)
{
    embrExampleBoardConsoleWrite(
        (const uint8_t *)pText, (uint16_t)strlen(pText)
    );
}

static _Noreturn void
s_stop
(
    void
)
{
    for (;;)
    {
        embrHalSystemDelayMs(1000U);
    }
}
