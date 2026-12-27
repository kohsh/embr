/**
 * @file main.c
 * @brief A UART that works while the program does something else: it receives into a ring,
 *        and sends from memory. At the other end somebody sends a known sequence when
 *        asked for it with one letter.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/dma.h>
#include <embr/hal/system.h>

/* ==== Constants =========================================================== */

#define STREAM_BYTES 65536U
#define REPLY_BYTES  4096U
#define RING_BYTES   256U
#define QUIET_MS     3U /**< Nothing more comes after that long. */

/* ==== Global Variables ==================================================== */

embrHalUartObj_t g_exampleUart;

/* ==== Static Variables ==================================================== */

static EMBR_HAL_DMA_BUFFER(s_ring, RING_BYTES);
static EMBR_HAL_DMA_BUFFER(s_reply, REPLY_BYTES);
static EMBR_HAL_DMA_BUFFER(s_letter, 1U);
static volatile uint32_t s_ready     = 0U; /**< Calls of s_onReady(). */
static volatile uint32_t s_sent      = 0U; /**< Calls of s_onSent(). */
static volatile uint32_t s_byteCount = 0U;
static volatile uint32_t s_byteWrong = 0U;
static volatile uint32_t s_toSend =
    0U; /**< Bytes that s_onEmpty() still sends. */

/* ==== Forward Declarations ================================================ */

static void     s_open(uint32_t baudrate);
static void     s_ask(char letter);
static void     s_receive(uint32_t total);
static void     s_pauses(void);
static void     s_overrun(void);
static void     s_cancel(void);
static void     s_byteByByte(void);
static uint32_t s_takeUntilQuiet(uint8_t *pOut, uint32_t max);
static uint8_t  s_sequence(uint32_t n);
static void     s_onReady(void *pCtx);
static void     s_onSent(void *pCtx, embrHalStatus_t status);
static void     s_onByte(void *pCtx, uint8_t byte);
static void     s_onEmpty(void *pCtx);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("uart_dma");
    for (uint32_t i = 0U; i < REPLY_BYTES; ++i)
    {
        s_reply[i] = s_sequence(i);
    }
    const embrHalUart_t *pUart = &g_exampleUart.iface;

    // The first thing ever sent goes byte by byte: that has to start by itself.
    s_open(115200U);
    embrHalAtomicStoreU32Rel(&s_toSend, 1U);
    pUart->pOps->setTxIrq(pUart->pCtx, true);
    s_receive(STREAM_BYTES);
    embrHalUartStopReceive(pUart);
    embrExamplePrint("64 KB at 115200 baud: complete");

    // Eight times as fast, and both ways at once.
    s_open(1000000U);
    s_ask('f');
    embrExampleRequire(
        embrHalUartStartTransmit(pUart, s_reply, REPLY_BYTES) == EMBR_HAL_OK,
        "the reply doesn't start"
    );
    embrExampleRequire(
        embrHalUartStartTransmit(pUart, s_reply, 1U) == EMBR_HAL_BUSY &&
            !embrHalUartTransmit(pUart, s_reply, 1U, 1U),
        "two at once"
    );
    s_receive(STREAM_BYTES);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_sent) == 2U, "not one callback a transfer"
    );
    embrExamplePrint("64 KB at 1 Mbaud, 4 KB back meanwhile: complete");

    s_pauses();
    s_overrun();
    s_cancel();
    embrHalUartStopReceive(pUart);
    s_byteByByte();
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

/** @brief Opens the UART and starts to receive. */
static void
s_open
(
    uint32_t baudrate
)
{
    const embrHalUartConfig_t config = {
        .uart      = EXAMPLE_UART,
        .baudrate  = baudrate,
        .pinTx     = EXAMPLE_UART_PIN_TX,
        .pinRx     = EXAMPLE_UART_PIN_RX,
        .irqPrio   = 5U,
        .rxByteCb  = s_onByte,
        .txEmptyCb = s_onEmpty,
        .txDoneCb  = s_onSent,
        .rxReadyCb = s_onReady,
        .pBackend  = EXAMPLE_UART_BACKEND,
    };
    embrExampleRequire(embrHalUartCreate(&g_exampleUart, &config), "no UART");
    const embrHalUart_t *pUart = &g_exampleUart.iface;
    embrExampleRequire(
        embrHalUartStartReceive(pUart, s_ring, RING_BYTES) == EMBR_HAL_OK,
        "it doesn't receive"
    );
    embrExampleRequire(
        embrHalUartStartReceive(pUart, s_ring, RING_BYTES) == EMBR_HAL_BUSY,
        "it receives twice"
    );
}

/** @brief Sends one letter, and waits until it has left the memory. */
static void
s_ask
(
    char letter
)
{
    const uint32_t before = embrHalAtomicLoadU32Acq(&s_sent);
    s_letter[0]           = (uint8_t)letter;
    embrExampleRequire(
        embrHalUartStartTransmit(&g_exampleUart.iface, s_letter, 1U) ==
            EMBR_HAL_OK,
        "it doesn't send"
    );
    const uint32_t start = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_sent) == before)
    {
        embrExampleRequire(
            embrHalSystemGetTickMs() - start < 10U, "it never says that it sent"
        );
    }
}

/** @brief Takes @p total bytes of the sequence as they come. */
static void
s_receive
(
    uint32_t total
)
{
    uint8_t  some[48];
    uint32_t got  = 0U;
    uint32_t last = embrHalSystemGetTickMs();
    while (got < total)
    {
        const uint16_t len =
            embrHalUartReceive(&g_exampleUart.iface, some, sizeof some);
        for (uint16_t i = 0U; i < len; ++i)
        {
            if (some[i] != s_sequence(got + i))
            {
                embrExamplePrintValue("wrong at", got + i);
                embrExampleRequire(false, "a byte is wrong");
            }
        }
        got                += len;
        const uint32_t now  = embrHalSystemGetTickMs();
        if (len != 0U)
        {
            last = now;
        }
        else if (now - last >= 20U)
        {
            embrExamplePrintValue("received", got);
            embrExampleRequire(false, "bytes are missing");
        }
    }
    embrExampleRequire(
        !embrHalUartTakeOverrun(&g_exampleUart.iface), "an overrun"
    );
}

/** @brief The callback says when a burst has ended, however short it was. */
static void
s_pauses
(
    void
)
{
    static const uint8_t kBursts[] = {1U, 7U, 19U, 64U, 137U};
    uint32_t             from      = 0U;
    embrHalAtomicStoreU32Rel(&s_ready, 0U);
    s_ask('p');
    for (uint32_t i = 0U; i < sizeof kBursts; ++i)
    {
        uint32_t       got   = 0U;
        const uint32_t start = embrHalSystemGetTickMs();
        while (got < kBursts[i])
        {
            // Only when told so: an interrupt that doesn't come is seen.
            while (embrHalAtomicLoadU32Acq(&s_ready) == 0U)
            {
                embrExampleRequire(
                    embrHalSystemGetTickMs() - start < 20U, "no callback"
                );
            }
            embrHalAtomicStoreU32Rel(&s_ready, 0U);
            uint8_t        some[RING_BYTES];
            const uint16_t len =
                embrHalUartReceive(&g_exampleUart.iface, some, sizeof some);
            for (uint16_t k = 0U; k < len; ++k)
            {
                embrExampleRequire(
                    some[k] == s_sequence(from + got + k), "a burst is wrong"
                );
            }
            got += len;
        }
        embrExampleRequire(got == kBursts[i], "two bursts at once");
        from += got;
    }
    embrExamplePrint("five bursts, each told by a callback");
}

/** @brief Nobody takes the bytes: the newest stay, and it is reported once. */
static void
s_overrun
(
    void
)
{
    enum
    {
        SENT = 612
    };
    uint8_t some[RING_BYTES + 1U];
    s_ask('o');
    embrHalSystemDelayMs(10U);
    const uint32_t got = s_takeUntilQuiet(some, sizeof some);
    embrExamplePrintValue("left after an overrun", got);
    embrExampleRequire(got == RING_BYTES, "the ring isn't full");
    for (uint32_t i = 0U; i < got; ++i)
    {
        embrExampleRequire(
            some[i] == s_sequence(SENT - RING_BYTES + i), "not the newest"
        );
    }
    embrExampleRequire(
        embrHalUartTakeOverrun(&g_exampleUart.iface), "no overrun"
    );
    embrExampleRequire(
        !embrHalUartTakeOverrun(&g_exampleUart.iface), "reported twice"
    );
    s_pauses();
}

/** @brief After a cancel nothing is sent and nobody is called. */
static void
s_cancel
(
    void
)
{
    const embrHalUart_t *pUart = &g_exampleUart.iface;
    s_ask('c');
    const uint32_t before = embrHalAtomicLoadU32Acq(&s_sent);
    embrExampleRequire(
        embrHalUartStartTransmit(pUart, s_reply, REPLY_BYTES) == EMBR_HAL_OK,
        "it doesn't start"
    );
    embrHalSystemDelayMs(2U);
    embrHalUartCancelTransmit(pUart);
    embrHalSystemDelayMs(10U);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_sent) == before, "called after a cancel"
    );
    embrExamplePrint("cancelled");
}

/** @brief After all that, an interrupt for each byte still works, both ways. */
static void
s_byteByByte
(
    void
)
{
    const embrHalUart_t *pUart = &g_exampleUart.iface;
    embrHalAtomicStoreU32Rel(&s_byteCount, 0U);
    embrExampleRequire(
        pUart->pOps->enableRxIrq(pUart->pCtx), "no byte interrupts"
    );
    s_ask('b');
    const uint32_t start = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_byteCount) < 50U)
    {
        embrExampleRequire(
            embrHalSystemGetTickMs() - start < 20U, "bytes are missing"
        );
    }
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_byteWrong) == 0U, "a byte is wrong"
    );
    embrExamplePrint("50 bytes, one by one");
}

static uint32_t
s_takeUntilQuiet
(
    uint8_t *pOut,
    uint32_t max
)
{
    uint32_t got  = 0U;
    uint32_t last = embrHalSystemGetTickMs();
    while (got < max && embrHalSystemGetTickMs() - last < QUIET_MS)
    {
        const uint16_t len = embrHalUartReceive(
            &g_exampleUart.iface, &pOut[got], (uint16_t)(max - got)
        );
        if (len != 0U)
        {
            got  += len;
            last  = embrHalSystemGetTickMs();
        }
    }
    return got;
}

/** @brief Byte @p n of what both ends send. */
static uint8_t
s_sequence
(
    uint32_t n
)
{
    return (uint8_t)((n * 73U) ^ (n >> 5U) ^ (n >> 11U) ^ 0xA5U);
}

static void
s_onReady
(
    void *pCtx
)
{
    (void)pCtx;
    embrHalAtomicStoreU32Rel(&s_ready, 1U);
}

static void
s_onSent
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    (void)pCtx;
    if (status == EMBR_HAL_OK)
    {
        embrHalAtomicStoreU32Rel(
            &s_sent, embrHalAtomicLoadU32Acq(&s_sent) + 1U
        );
    }
}

static void
s_onByte
(
    void   *pCtx,
    uint8_t byte
)
{
    (void)pCtx;
    const uint32_t n = embrHalAtomicLoadU32Acq(&s_byteCount);
    if (byte != s_sequence(n))
    {
        embrHalAtomicStoreU32Rel(&s_byteWrong, 1U);
    }
    embrHalAtomicStoreU32Rel(&s_byteCount, n + 1U);
}

/** @brief Asks for the first stream, byte by byte: 's'. */
static void
s_onEmpty
(
    void *pCtx
)
{
    (void)pCtx;
    const embrHalUart_t *pUart = &g_exampleUart.iface;
    if (embrHalAtomicLoadU32Acq(&s_toSend) != 0U)
    {
        embrHalAtomicStoreU32Rel(&s_toSend, 0U);
        pUart->pOps->writeByteIsr(pUart->pCtx, (uint8_t)'s');
    }
    else
    {
        pUart->pOps->setTxIrq(pUart->pCtx, false);
    }
}
