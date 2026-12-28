/**
 * @file main.c
 * @brief A UART wakes the chip. The first byte only does that; the message after it arrives
 *        whole.
 */

/* ==== Application Includes ================================================ */
#include "../uart_dma/pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/dma.h>
#include <embr/hal/power.h>
#include <embr/hal/system.h>
#include <embr/hal/uart.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define ROUNDS     9U
#define RING_BYTES 64U
#define AT_MOST_MS 2000U /**< Nobody has woken it. */
#define SETTLE_MS                                                              \
    8U /**< What comes that soon after waking belongs to the first byte. */
#define MESSAGE_MS 100U

/* ==== Global Variables ==================================================== */

embrHalUartObj_t g_exampleUart;

/* ==== Static Variables ==================================================== */

static EMBR_HAL_DMA_BUFFER(s_ring, RING_BYTES);

static const embrHalWakePin_t kStartBit = {
    .pin   = EXAMPLE_UART_PIN_RX,
    .pull  = EMBR_HAL_GPIO_PULL_UP,
    .bHigh = false,
};

/* ==== Forward Declarations ================================================ */

static void s_sleepUntilByte(void);
static void s_wait(uint32_t ms);
static void s_requireMessage(uint32_t round);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("sleep_uart");
    static const embrHalUartConfig_t kConfig = {
        .uart     = EXAMPLE_UART,
        .baudrate = 115200U,
        .pinTx    = EXAMPLE_UART_PIN_TX,
        .pinRx    = EXAMPLE_UART_PIN_RX,
        .irqPrio  = 6U,
        .pBackend = EXAMPLE_UART_BACKEND,
    };
    embrExampleRequire(embrHalUartCreate(&g_exampleUart, &kConfig), "no UART");
    for (uint32_t round = 1U; round <= ROUNDS; ++round)
    {
        static const uint8_t kAsk = '?';
        embrExampleRequire(
            embrHalUartTransmit(&g_exampleUart.iface, &kAsk, 1U, 100U),
            "it can't send"
        );
        s_sleepUntilByte();
        embrExampleRequire(
            embrHalUartStartReceive(&g_exampleUart.iface, s_ring, RING_BYTES) ==
                EMBR_HAL_OK,
            "it can't receive"
        );
        s_wait(SETTLE_MS);
        uint8_t rest[RING_BYTES];
        (void)embrHalUartReceive(&g_exampleUart.iface, rest, sizeof rest);
        s_requireMessage(round);
        embrHalUartStopReceive(&g_exampleUart.iface); // Or it keeps the clocks
    }
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_sleepUntilByte
(
    void
)
{
    static const embrHalSleepConfig_t kSleep = {
        .deepest     = EMBR_HAL_SLEEP_CLOCKS,
        .wakeAfterMs = AT_MOST_MS,
        .pPins       = &kStartBit,
        .pinCount    = 1U,
    };
    embrHalSleepResult_t result = {0};
    do
    {
        // Sending its question keeps it awake at first, and ends in an interrupt.
        embrExampleRequire(
            embrHalSleep(&kSleep, &result) == EMBR_HAL_OK, "no sleep"
        );
    } while (result.level != EMBR_HAL_SLEEP_CLOCKS &&
             result.wokenBy == EMBR_HAL_WAKE_IRQ);
    embrExampleRequire(
        result.wokenBy != EMBR_HAL_WAKE_TIME, "the byte didn't wake it"
    );
}

static void
s_wait
(
    uint32_t ms
)
{
    const uint32_t start = embrHalSystemGetTickMs();
    while (embrHalSystemGetTickMs() - start < ms)
    {
    }
}

/** @brief "message <round>", and nothing else. */
static void
s_requireMessage
(
    uint32_t round
)
{
    char           text[RING_BYTES] = {0};
    char           wanted[]         = "message ?\n";
    const size_t   length           = sizeof wanted - 1U;
    size_t         have             = 0U;
    const uint32_t start            = embrHalSystemGetTickMs();
    wanted[length - 2U]             = (char)('0' + (char)round);
    while (have < length && embrHalSystemGetTickMs() - start < MESSAGE_MS)
    {
        have += embrHalUartReceive(
            &g_exampleUart.iface, (uint8_t *)&text[have],
            (uint16_t)(sizeof text - 1U - have)
        );
    }
    embrExamplePrint(text);
    embrExampleRequire(strcmp(text, wanted) == 0, "the message isn't whole");
}
