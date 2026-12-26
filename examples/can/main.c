/**
 * @file main.c
 * @brief Exercises CAN (and CAN FD on STM32G474): internal loopback, exchange
 *        with a peer node, acceptance filtering, 1000 frames under load without
 *        loss, bus-off and recovery, and 64-byte CAN FD (or unsupported error
 *        on classic-only chips).
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/can.h>
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define CAN_IRQ_PRIO     (5U)
#define CAN_TIMEOUT_MS   (1000U)
#define CAN_LOAD_FRAMES  (1000U)
#define CAN_BURST_SIZE   (3U) /**< Fits STM32G4's 3-slot hardware RX FIFO 0. */
#define CAN_ID_ECHO_REQ  (0x100U)
#define CAN_ID_REPLY     (0x101U)
#define CAN_ID_FILTER    (0x102U)
#define CAN_ID_LOAD      (0x103U)
#define CAN_ID_BUS_ERR   (0x104U)

/* ==== Static Variables ==================================================== */

static embrHalCanObj_t   s_can;
static volatile uint32_t s_rxCallbacks  = 0U;
static volatile uint32_t s_sawBusOff    = 0U;
static volatile uint32_t s_sawRecovered = 0U;

/* ==== Forward Declarations ================================================ */

static void s_onRx(void *pCtx);
static void s_onState(void *pCtx, embrHalCanState_t state);
static void s_testLoopback(void);
static void s_testPeerExchange(const embrHalCan_t *pCan);
static void s_testFilter(const embrHalCan_t *pCan);
static void s_testFd(const embrHalCan_t *pCan);
static void s_testLoad1000(const embrHalCan_t *pCan);
static void s_testBusOffRecovery(const embrHalCan_t *pCan);

#ifdef CAN_IRQ_HANDLER
void CAN_IRQ_HANDLER(void);
#endif

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("can");

    s_testLoopback();

    // Open in NORMAL mode accepting only peer replies on standard ID 0x101.
    const embrHalCanConfig_t cfg = {
        .unit        = CAN_UNIT,
        .bitrate     = CAN_BITRATE,
        .dataBitrate = CAN_DATA_BITRATE,
        .pinTx       = CAN_PIN_TX,
        .pinRx       = CAN_PIN_RX,
        .mode        = EMBR_HAL_CAN_MODE_NORMAL,
        .filter      = {.id = CAN_ID_REPLY, .mask = 0x7FFU, .bExtended = false},
        .irqPrio     = CAN_IRQ_PRIO,
        .rxCb        = s_onRx,
        .stateCb     = s_onState,
        .pCbCtx      = NULL,
    };
    embrExampleRequire(embrHalCanCreate(&s_can, &cfg), "can create normal");
    const embrHalCan_t *pCan = &s_can.iface;

    s_testPeerExchange(pCan);
    s_testFilter(pCan);
    s_testFd(pCan);
    s_testLoad1000(pCan);
    s_testBusOffRecovery(pCan);

    embrHalCanStop(pCan);
    embrExamplePass();
}

#ifdef CAN_IRQ_HANDLER
void
CAN_IRQ_HANDLER
(
    void
)
{
    embrHalCanIrqHandler(&s_can);
}
#endif

/* ==== Static Function Implementations ===================================== */

static void
s_onRx
(
    void *pCtx
)
{
    (void)pCtx;
    const uint32_t c = embrHalAtomicLoadU32Acq(&s_rxCallbacks);
    embrHalAtomicStoreU32Rel(&s_rxCallbacks, c + 1U);
}

static void
s_onState
(
    void             *pCtx,
    embrHalCanState_t state
)
{
    (void)pCtx;
    if (state == EMBR_HAL_CAN_STATE_BUS_OFF)
    {
        embrHalAtomicStoreU32Rel(&s_sawBusOff, 1U);
    }
    else if (state == EMBR_HAL_CAN_STATE_ACTIVE &&
             embrHalAtomicLoadU32Acq(&s_sawBusOff) != 0U)
    {
        embrHalAtomicStoreU32Rel(&s_sawRecovered, 1U);
    }
}

static void
s_testLoopback
(
    void
)
{
    const embrHalCanConfig_t cfg = {
        .unit        = CAN_UNIT,
        .bitrate     = CAN_BITRATE,
        .dataBitrate = CAN_DATA_BITRATE,
        .pinTx       = CAN_PIN_TX,
        .pinRx       = CAN_PIN_RX,
        .mode        = EMBR_HAL_CAN_MODE_LOOPBACK,
        .filter      = {.id = 0x100U, .mask = 0x7F0U, .bExtended = false},
        .irqPrio     = CAN_IRQ_PRIO,
        .rxCb        = s_onRx,
        .stateCb     = s_onState,
        .pCbCtx      = NULL,
    };
    embrHalAtomicStoreU32Rel(&s_rxCallbacks, 0U);
    embrExampleRequire(embrHalCanCreate(&s_can, &cfg), "can create loopback");
    const embrHalCan_t *pCan = &s_can.iface;

    embrHalCanFrame_t tx = {
        .id   = 0x105U,
        .len  = 8U,
        .data = {0x10U, 0x21U, 0x32U, 0x43U, 0x54U, 0x65U, 0x76U, 0x87U},
    };
    embrExampleRequire(
        embrHalCanSend(pCan, &tx, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
        "loopback send"
    );

    embrHalCanFrame_t rx = {0};
    embrExampleRequire(
        embrHalCanReceive(pCan, &rx, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
        "loopback receive"
    );
    embrExampleRequire(
        rx.id == tx.id && !rx.bExtended && rx.len == tx.len &&
            memcmp(rx.data, tx.data, tx.len) == 0,
        "loopback mismatch"
    );
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_rxCallbacks) >= 1U, "loopback rxCb"
    );
    embrExampleRequire(embrHalCanTakeLost(pCan) == 0U, "loopback lost");

    embrHalCanStop(pCan);
    embrExamplePrint("loopback ok");
}

static void
s_testPeerExchange
(
    const embrHalCan_t *pCan
)
{
    embrHalCanFrame_t tx = {
        .id   = CAN_ID_ECHO_REQ,
        .len  = 8U,
        .data = {0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U, 0x88U},
    };
    embrExampleRequire(
        embrHalCanSend(pCan, &tx, CAN_TIMEOUT_MS) == EMBR_HAL_OK, "echo send"
    );

    embrHalCanFrame_t rx = {0};
    embrExampleRequire(
        embrHalCanReceive(pCan, &rx, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
        "echo receive"
    );
    embrExampleRequire(
        rx.id == CAN_ID_REPLY && rx.len == 8U && !rx.bFd, "echo header"
    );
    for (uint8_t i = 0U; i < 8U; ++i)
    {
        embrExampleRequire(
            rx.data[i] == (uint8_t)(tx.data[i] ^ 0x5AU), "echo payload"
        );
    }
    embrExamplePrint("exchange ok");
}

static void
s_testFilter
(
    const embrHalCan_t *pCan
)
{
    embrHalCanFrame_t probe = {
        .id   = CAN_ID_FILTER,
        .len  = 2U,
        .data = {0xCAU, 0xFEU},
    };
    embrExampleRequire(
        embrHalCanSend(pCan, &probe, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
        "filter probe send"
    );

    // Peer sends 0x200 (std, rejected), 0x105 (ext, rejected), and 0x101 (accepted).
    embrHalCanFrame_t rx = {0};
    embrExampleRequire(
        embrHalCanReceive(pCan, &rx, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
        "filter accepted frame missing"
    );
    embrExampleRequire(
        rx.id == CAN_ID_REPLY && !rx.bExtended && rx.len == 4U &&
            rx.data[0] == 0xCAU && rx.data[1] == 0xFEU && rx.data[2] == 0xF1U &&
            rx.data[3] == 0x7EU,
        "filter let wrong frame through"
    );
    embrExampleRequire(
        embrHalCanReceive(pCan, &rx, 0U) == EMBR_HAL_TIMEOUT,
        "unexpected extra frame passed filter"
    );
    embrExamplePrint("filter ok");
}

static void
s_testFd
(
    const embrHalCan_t *pCan
)
{
    embrHalCanFrame_t fd = {
        .id             = CAN_ID_ECHO_REQ,
        .bFd            = true,
        .bBitRateSwitch = true,
        .len            = 64U,
    };
    for (uint8_t i = 0U; i < 64U; ++i)
    {
        fd.data[i] = (uint8_t)((i * 3U) ^ 0xA5U);
    }

#if CAN_HAS_FD
    embrExampleRequire(
        embrHalCanSend(pCan, &fd, CAN_TIMEOUT_MS) == EMBR_HAL_OK, "fd64 send"
    );
    embrHalCanFrame_t rx = {0};
    embrExampleRequire(
        embrHalCanReceive(pCan, &rx, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
        "fd64 receive"
    );
    embrExampleRequire(
        rx.id == CAN_ID_REPLY && rx.bFd && rx.bBitRateSwitch && rx.len == 64U,
        "fd64 header"
    );
    for (uint8_t i = 0U; i < 64U; ++i)
    {
        embrExampleRequire(
            rx.data[i] == (uint8_t)(fd.data[i] ^ 0x5AU), "fd64 payload"
        );
    }
    embrExamplePrint("fd64 ok");
#else
    embrExampleRequire(
        embrHalCanSend(pCan, &fd, CAN_TIMEOUT_MS) == EMBR_HAL_UNSUPPORTED,
        "classic controller accepted FD frame"
    );
    embrExamplePrint("fd unsupported ok");
#endif
}

static void
s_testLoad1000
(
    const embrHalCan_t *pCan
)
{
    uint32_t sent = 0U;
    uint32_t recd = 0U;

    while (recd < CAN_LOAD_FRAMES)
    {
        // Send a burst of frames so the ISR ring buffers concurrent traffic.
        for (uint32_t b = 0U; b < CAN_BURST_SIZE && sent < CAN_LOAD_FRAMES; ++b)
        {
            embrHalCanFrame_t tx = {
                .id  = CAN_ID_LOAD,
                .len = 8U,
            };
            tx.data[0] = (uint8_t)(sent & 0xFFU);
            tx.data[1] = (uint8_t)((sent >> 8U) & 0xFFU);
            tx.data[2] = (uint8_t)((sent >> 16U) & 0xFFU);
            tx.data[3] = (uint8_t)((sent >> 24U) & 0xFFU);
            tx.data[4] = (uint8_t)(sent ^ 0x55U);
            tx.data[5] = 0xAAU;
            tx.data[6] = 0x12U;
            tx.data[7] = 0x34U;
            embrExampleRequire(
                embrHalCanSend(pCan, &tx, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
                "load send"
            );
            sent++;
        }

        // Drain all replies queued by the burst.
        while (recd < sent)
        {
            embrHalCanFrame_t rx = {0};
            embrExampleRequire(
                embrHalCanReceive(pCan, &rx, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
                "load receive"
            );
            const uint32_t seq = (uint32_t)rx.data[0] |
                                 ((uint32_t)rx.data[1] << 8U) |
                                 ((uint32_t)rx.data[2] << 16U) |
                                 ((uint32_t)rx.data[3] << 24U);
            embrExampleRequire(
                rx.id == CAN_ID_REPLY && rx.len == 8U && seq == recd &&
                    rx.data[4] == (uint8_t)((recd ^ 0x55U) ^ 0x33U),
                "load sequence mismatch"
            );
            recd++;
        }
    }

    embrExampleRequire(embrHalCanTakeLost(pCan) == 0U, "frames lost under load");
    embrExamplePrintValue("load frames ok", recd);
}

static void
s_testBusOffRecovery
(
    const embrHalCan_t *pCan
)
{
    embrHalAtomicStoreU32Rel(&s_sawBusOff, 0U);
    embrHalAtomicStoreU32Rel(&s_sawRecovered, 0U);

    // Ask the peer node to hold the bus in dominant error and wait for its ACK.
    embrHalCanFrame_t trig = {.id = CAN_ID_BUS_ERR, .len = 1U, .data = {1U}};
    embrExampleRequire(
        embrHalCanSend(pCan, &trig, CAN_TIMEOUT_MS) == EMBR_HAL_OK,
        "bus-off trigger send"
    );
    embrHalCanFrame_t ack = {0};
    embrExampleRequire(
        embrHalCanReceive(pCan, &ack, CAN_TIMEOUT_MS) == EMBR_HAL_OK &&
            ack.id == CAN_ID_REPLY && ack.len == 2U && ack.data[0] == 0xE4U,
        "bus-off trigger ack"
    );

    // Keep transmitting until TEC reaches 256 and controller enters Bus Off.
    embrHalCanFrame_t probe = {.id = CAN_ID_ECHO_REQ, .len = 1U, .data = {0U}};
    for (uint32_t i = 0U; i < 64U; ++i)
    {
        if (embrHalCanGetState(pCan) == EMBR_HAL_CAN_STATE_BUS_OFF)
        {
            break;
        }
        (void)embrHalCanSend(pCan, &probe, 50U);
    }
    embrExampleRequire(
        embrHalCanGetState(pCan) == EMBR_HAL_CAN_STATE_BUS_OFF &&
            embrHalAtomicLoadU32Acq(&s_sawBusOff) != 0U,
        "did not enter bus-off"
    );

    // Initiate bus-off recovery and wait for ACTIVE state.
    embrExampleRequire(embrHalCanRecover(pCan) == EMBR_HAL_OK, "recover call");
    const uint32_t startMs = embrHalSystemGetTickMs();
    while (embrHalCanGetState(pCan) != EMBR_HAL_CAN_STATE_ACTIVE)
    {
        embrExampleRequire(
            (embrHalSystemGetTickMs() - startMs) < CAN_TIMEOUT_MS,
            "bus-off recovery timed out"
        );
    }
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_sawRecovered) != 0U,
        "stateCb missed recovery"
    );

    // Post-recovery echo proves bus traffic works again.
    s_testPeerExchange(pCan);
    embrExamplePrint("bus-off recovery ok");
}
