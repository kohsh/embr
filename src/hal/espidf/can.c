/**
 * @file can.c
 * @brief ESP32-P4 and ESP32-S3 TWAI (classic CAN 2.0) HAL implementation.
 *
 * Uses ESP-IDF's `twai_hal` / `twai_ll` directly with our own ISR, portable
 * bit-timing calculation, and lock-free RX ring / cross-core stop gate in
 * `embr/hal/can.h`. CAN FD is not supported by TWAI hardware: configuring
 * `dataBitrate != 0` fails Create() and sending an FD frame returns
 * #EMBR_HAL_UNSUPPORTED.
 */

/* ==== Application Includes ================================================ */
#include "pin_route.h"

#include <embr/hal/atomic.h>
#include <embr/hal/can.h>

/* ==== System Includes ===================================================== */
#include <driver/gpio.h>
#include <esp_intr_alloc.h>
#include <esp_private/esp_clk.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <hal/twai_hal.h>
#include <hal/twai_ll.h>
#include <soc/soc_caps.h>
#include <soc/twai_periph.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ==== Constants =========================================================== */

/** @brief Interrupts enabled on TWAI: RI, TI, EI, EPI. */
#define ESPIDF_TWAI_INTR_MASK                                                  \
    ((uint32_t)TWAI_LL_INTR_RI | (uint32_t)TWAI_LL_INTR_TI |                   \
     (uint32_t)TWAI_LL_INTR_EI | (uint32_t)TWAI_LL_INTR_EPI)

/* SJA1000 / ESP32 TWAI register limits (ESP32-S3 TRM §29, ESP32-P4 TRM). */
static const embrHalCanTimingLimits_t kTwaiLimits = {
    .brpMin   = SOC_TWAI_BRP_MIN,
    .brpMax   = SOC_TWAI_BRP_MAX,
    .brpStep  = 2U,
    .tseg1Min = 1U,
    .tseg1Max = 16U,
    .tseg2Min = 1U,
    .tseg2Max = 8U,
    .sjwMax   = 4U,
};

/* ==== Internal Types ====================================================== */

typedef struct espIdfCan
{
    uint8_t             unit;
    twai_hal_context_t  hal;
    intr_handle_t       intr;
    portMUX_TYPE        hwLock;
    embrHalCanMode_t    mode;
    twai_mode_t         twaiMode;
    embrHalCanFilter_t  filter;
    embrHalCanRxFn_t    rxCb;
    embrHalCanStateFn_t stateCb;
    void               *pCbCtx;
    volatile uint32_t   state;
    embrHalCanIrqGate_t gate;
    embrHalCanRxRing_t  rxRing;
} espIdfCan_t;

_Static_assert(
    sizeof(espIdfCan_t) <= EMBR_HAL_CAN_STORAGE_SIZE,
    "EMBR_HAL_CAN_STORAGE_SIZE is too small for espIdfCan_t"
);
_Static_assert(
    _Alignof(espIdfCan_t) <= 8U,
    "espIdfCan_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalCanObj_t, storage) % 8U) == 0U,
    "embrHalCanObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static int               s_intrFlags(uint32_t irqPrio);
static twai_mode_t       s_mapMode(embrHalCanMode_t mode);
static void              s_buildFilter(
    const embrHalCanFilter_t *pFilter,
    twai_filter_config_t     *pOut
);
static embrHalCanState_t s_computeState(twai_hal_context_t *pHal);
static void              s_canIsr(void *pArg);
static embrHalStatus_t   s_canSend(
    void                    *pCtx,
    const embrHalCanFrame_t *pFrame,
    uint32_t                 timeoutMs
);
static embrHalStatus_t   s_canReceive(
    void              *pCtx,
    embrHalCanFrame_t *pFrame,
    uint32_t           timeoutMs
);
static uint32_t          s_canTakeLost(void *pCtx);
static embrHalCanState_t s_canGetState(void *pCtx);
static embrHalStatus_t   s_canRecover(void *pCtx);
static void              s_canStop(void *pCtx);

static const embrHalCanOps_t kEspIdfCanOps = {
    .send     = s_canSend,
    .receive  = s_canReceive,
    .takeLost = s_canTakeLost,
    .getState = s_canGetState,
    .recover  = s_canRecover,
    .stop     = s_canStop,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalCanCreate
(
    embrHalCanObj_t          *pObj,
    const embrHalCanConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL || pCfg->unit >= SOC_TWAI_CONTROLLER_NUM ||
        pCfg->dataBitrate != 0U || !embrHalEspIdfPinIsValid(pCfg->pinTx) ||
        !embrHalEspIdfPinIsValid(pCfg->pinRx))
    {
        return false;
    }

#if defined(CONFIG_IDF_TARGET_ESP32P4)
    const uint32_t            clockHz = (uint32_t)esp_clk_xtal_freq();
    const twai_clock_source_t clkSrc  = TWAI_CLK_SRC_XTAL;
#else
    const uint32_t            clockHz = (uint32_t)esp_clk_apb_freq();
    const twai_clock_source_t clkSrc  = TWAI_CLK_SRC_APB;
#endif

    embrHalCanBitTiming_t timing = {0};
    if (!embrHalCanCalcTiming(clockHz, pCfg->bitrate, &kTwaiLimits, &timing))
    {
        return false;
    }

    const int txPin = (int)embrHalPinNumber(pCfg->pinTx);
    const int rxPin = (int)embrHalPinNumber(pCfg->pinRx);
    if (gpio_set_direction((gpio_num_t)txPin, GPIO_MODE_OUTPUT) != ESP_OK ||
        gpio_set_direction((gpio_num_t)rxPin, GPIO_MODE_INPUT) != ESP_OK)
    {
        return false;
    }
    const int txSig = twai_controller_periph_signals.controllers[pCfg->unit].tx_sig;
    const int rxSig = twai_controller_periph_signals.controllers[pCfg->unit].rx_sig;
    esp_rom_gpio_connect_out_signal(txPin, txSig, false, false);
    esp_rom_gpio_connect_in_signal(rxPin, rxSig, false);

    PERIPH_RCC_ATOMIC()
    {
        twai_ll_enable_bus_clock((int)pCfg->unit, true);
        twai_ll_reset_register((int)pCfg->unit);
        twai_ll_set_clock_source((int)pCfg->unit, clkSrc);
        twai_ll_enable_clock((int)pCfg->unit, true);
    }

    espIdfCan_t *pHw = (espIdfCan_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->unit     = pCfg->unit;
    pHw->hwLock   = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    pHw->mode     = pCfg->mode;
    pHw->twaiMode = s_mapMode(pCfg->mode);
    pHw->filter   = pCfg->filter;
    pHw->rxCb     = pCfg->rxCb;
    pHw->stateCb  = pCfg->stateCb;
    pHw->pCbCtx   = pCfg->pCbCtx;
    embrHalAtomicStoreU32Rel(&pHw->state, (uint32_t)EMBR_HAL_CAN_STATE_ACTIVE);
    embrHalCanIrqGateInit(&pHw->gate);
    embrHalCanRxRingInit(&pHw->rxRing);

    const twai_hal_config_t halCfg = {
        .controller_id   = (int)pCfg->unit,
        .clock_source_hz = clockHz,
    };
    if (!twai_hal_init(&pHw->hal, &halCfg))
    {
        return false;
    }

    const twai_timing_config_t tCfg = {
        .clk_src              = clkSrc,
        .quanta_resolution_hz = 0U,
        .brp                  = timing.brp,
        .tseg_1               = (uint8_t)timing.tseg1,
        .tseg_2               = (uint8_t)timing.tseg2,
        .sjw                  = (uint8_t)timing.sjw,
        .triple_sampling      = false,
    };
    twai_filter_config_t fCfg = {0};
    s_buildFilter(&pCfg->filter, &fCfg);
    twai_hal_configure(&pHw->hal, &tCfg, &fCfg, ESPIDF_TWAI_INTR_MASK, -1);

    pObj->iface.pOps        = &kEspIdfCanOps;
    pObj->iface.pCtx        = pHw;
    pObj->iface.bSupportsFd = false;
    pObj->iface.bFdEnabled  = false;
    EMBR_HAL_LOCK_BIND(pObj);

    const int irqId =
        twai_controller_periph_signals.controllers[pCfg->unit].irq_id;
    if (esp_intr_alloc(
            irqId, s_intrFlags(pCfg->irqPrio), s_canIsr, pObj, &pHw->intr
        ) != ESP_OK)
    {
        twai_hal_deinit(&pHw->hal);
        return false;
    }

    portENTER_CRITICAL(&pHw->hwLock);
    twai_hal_start(&pHw->hal, pHw->twaiMode);
    portEXIT_CRITICAL(&pHw->hwLock);
    return true;
}

void
embrHalCanIrqHandler
(
    embrHalCanObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    espIdfCan_t *pHw = (espIdfCan_t *)pObj->iface.pCtx;
    if (!embrHalCanIrqGateEnter(&pHw->gate))
    {
        (void)twai_ll_get_and_clear_intrs(pHw->hal.dev);
        return;
    }

    bool              bStateChanged = false;
    embrHalCanState_t newState      = EMBR_HAL_CAN_STATE_ACTIVE;
    uint32_t          rxCount       = 0U;

    portENTER_CRITICAL_ISR(&pHw->hwLock);
    const uint32_t events = twai_hal_get_events(&pHw->hal);

    if ((events & TWAI_HAL_EVENT_RX_BUFF_FRAME) != 0U)
    {
        while (twai_hal_get_rx_msg_count(&pHw->hal) > 0U)
        {
            twai_hal_frame_t raw = {0};
            if (!twai_hal_read_rx_buffer_and_clear(&pHw->hal, &raw))
            {
#ifndef SOC_TWAI_SUPPORTS_RX_STATUS
                const uint32_t lost = twai_hal_clear_rx_fifo_overrun(&pHw->hal);
                for (uint32_t i = 0U; i < lost; ++i)
                {
                    embrHalCanRxRingNoteLostIsr(&pHw->rxRing);
                }
                break;
#else
                embrHalCanRxRingNoteLostIsr(&pHw->rxRing);
                continue;
#endif
            }
            twai_message_t msg = {0};
            twai_hal_parse_frame(&raw, &msg);
            const bool bExt = ((msg.flags & TWAI_MSG_FLAG_EXTD) != 0U);
            if (!embrHalCanFilterMatches(&pHw->filter, msg.identifier, bExt))
            {
                continue;
            }
            embrHalCanFrame_t frame = {0};
            frame.id        = msg.identifier;
            frame.bExtended = bExt;
            frame.bRemote   = ((msg.flags & TWAI_MSG_FLAG_RTR) != 0U);
            frame.len       = (msg.data_length_code <= 8U)
                                  ? msg.data_length_code
                                  : 8U;
            if (!frame.bRemote && frame.len > 0U)
            {
                memcpy(frame.data, msg.data, frame.len);
            }
            if (embrHalCanRxRingPushIsr(&pHw->rxRing, &frame))
            {
                ++rxCount;
            }
        }
    }

    if ((events & TWAI_HAL_EVENT_BUS_RECOV_CPLT) != 0U)
    {
        // twai_hal_get_events() puts the peripheral in reset mode when recovery
        // completes; restart it in the configured operating mode immediately.
        twai_hal_start(&pHw->hal, pHw->twaiMode);
    }

    const embrHalCanState_t cur  = s_computeState(&pHw->hal);
    const uint32_t          prev = embrHalAtomicLoadU32Acq(&pHw->state);
    if ((uint32_t)cur != prev)
    {
        embrHalAtomicStoreU32Rel(&pHw->state, (uint32_t)cur);
        bStateChanged = true;
        newState      = cur;
    }
    portEXIT_CRITICAL_ISR(&pHw->hwLock);

    if (pHw->rxCb != NULL)
    {
        for (uint32_t i = 0U; i < rxCount; ++i)
        {
            pHw->rxCb(pHw->pCbCtx);
        }
    }
    if (bStateChanged && pHw->stateCb != NULL)
    {
        pHw->stateCb(pHw->pCbCtx, newState);
    }

    embrHalCanIrqGateExit(&pHw->gate);
}

/* ==== Static Function Implementations ===================================== */

static int
s_intrFlags
(
    uint32_t irqPrio
)
{
    if (irqPrio <= 5U)
    {
        return ESP_INTR_FLAG_LEVEL3;
    }
    if (irqPrio <= 10U)
    {
        return ESP_INTR_FLAG_LEVEL2;
    }
    return ESP_INTR_FLAG_LEVEL1;
}

static twai_mode_t
s_mapMode
(
    embrHalCanMode_t mode
)
{
    switch (mode)
    {
        case EMBR_HAL_CAN_MODE_LOOPBACK: return TWAI_MODE_NO_ACK;
        case EMBR_HAL_CAN_MODE_LISTEN_ONLY: return TWAI_MODE_LISTEN_ONLY;
        default: return TWAI_MODE_NORMAL;
    }
}

static void
s_buildFilter
(
    const embrHalCanFilter_t *pFilter,
    twai_filter_config_t     *pOut
)
{
    // SJA1000 single filter: mask bits of 1 mean "don't care" (inverted from ours).
    pOut->single_filter = true;
    if (!pFilter->bExtended)
    {
        const uint32_t id   = (pFilter->id & EMBR_HAL_CAN_STD_ID_MAX) << 21U;
        const uint32_t mask = (~(pFilter->mask & EMBR_HAL_CAN_STD_ID_MAX) << 21U) |
                              0x001FFFFFU;
        pOut->acceptance_code = id;
        pOut->acceptance_mask = mask;
    }
    else
    {
        const uint32_t id   = (pFilter->id & EMBR_HAL_CAN_EXT_ID_MAX) << 3U;
        const uint32_t mask = (~(pFilter->mask & EMBR_HAL_CAN_EXT_ID_MAX) << 3U) |
                              0x00000007U;
        pOut->acceptance_code = id;
        pOut->acceptance_mask = mask;
    }
}

static embrHalCanState_t
s_computeState
(
    twai_hal_context_t *pHal
)
{
    if (twai_hal_check_state_flags(pHal, TWAI_HAL_STATE_FLAG_BUS_OFF))
    {
        return EMBR_HAL_CAN_STATE_BUS_OFF;
    }
    const uint32_t status = twai_ll_get_status(pHal->dev);
    if ((status & TWAI_LL_STATUS_BS) != 0U)
    {
        return EMBR_HAL_CAN_STATE_BUS_OFF;
    }
    const uint32_t tec = twai_hal_get_tec(pHal);
    const uint32_t rec = twai_hal_get_rec(pHal);
    if (tec >= 128U || rec >= 128U)
    {
        return EMBR_HAL_CAN_STATE_PASSIVE;
    }
    if ((status & TWAI_LL_STATUS_ES) != 0U || tec >= 96U || rec >= 96U)
    {
        return EMBR_HAL_CAN_STATE_WARNING;
    }
    return EMBR_HAL_CAN_STATE_ACTIVE;
}

static void
s_canIsr
(
    void *pArg
)
{
    embrHalCanIrqHandler((embrHalCanObj_t *)pArg);
}

static embrHalStatus_t
s_canSend
(
    void                    *pCtx,
    const embrHalCanFrame_t *pFrame,
    uint32_t                 timeoutMs
)
{
    espIdfCan_t *pHw = (espIdfCan_t *)pCtx;
    if (pHw == NULL || pHw->hal.dev == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (pHw->mode == EMBR_HAL_CAN_MODE_LISTEN_ONLY)
    {
        return EMBR_HAL_INVALID;
    }

    twai_message_t msg   = {0};
    msg.identifier       = pFrame->id;
    msg.data_length_code = pFrame->len;
    if (pFrame->bExtended)
    {
        msg.flags |= TWAI_MSG_FLAG_EXTD;
    }
    if (pFrame->bRemote)
    {
        msg.flags |= TWAI_MSG_FLAG_RTR;
    }
    if (pHw->mode == EMBR_HAL_CAN_MODE_LOOPBACK)
    {
        msg.flags |= TWAI_MSG_FLAG_SELF;
    }
    if (!pFrame->bRemote && pFrame->len > 0U)
    {
        memcpy(msg.data, pFrame->data, pFrame->len);
    }

    twai_hal_frame_t raw = {0};
    twai_hal_format_frame(&msg, &raw);

    const int64_t startUs = esp_timer_get_time();
    while (true)
    {
        portENTER_CRITICAL(&pHw->hwLock);
        const bool bBusOff =
            twai_hal_check_state_flags(&pHw->hal, TWAI_HAL_STATE_FLAG_BUS_OFF) ||
            ((twai_ll_get_status(pHw->hal.dev) & TWAI_LL_STATUS_BS) != 0U);
        if (bBusOff)
        {
            portEXIT_CRITICAL(&pHw->hwLock);
            return EMBR_HAL_ERROR;
        }
        const bool bFree =
            ((twai_ll_get_status(pHw->hal.dev) & TWAI_LL_STATUS_TBS) != 0U) &&
            !twai_hal_check_state_flags(
                &pHw->hal, TWAI_HAL_STATE_FLAG_TX_BUFF_OCCUPIED
            );
        if (bFree)
        {
            twai_hal_set_tx_buffer_and_transmit(&pHw->hal, &raw);
            portEXIT_CRITICAL(&pHw->hwLock);
            return EMBR_HAL_OK;
        }
        portEXIT_CRITICAL(&pHw->hwLock);

        if (timeoutMs == 0U ||
            (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
             (esp_timer_get_time() - startUs) >= ((int64_t)timeoutMs * 1000LL)))
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}

static embrHalStatus_t
s_canReceive
(
    void              *pCtx,
    embrHalCanFrame_t *pFrame,
    uint32_t           timeoutMs
)
{
    espIdfCan_t *pHw = (espIdfCan_t *)pCtx;
    if (pHw == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    const int64_t startUs = esp_timer_get_time();
    while (!embrHalCanRxRingPop(&pHw->rxRing, pFrame))
    {
        if (timeoutMs == 0U ||
            (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
             (esp_timer_get_time() - startUs) >= ((int64_t)timeoutMs * 1000LL)))
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
    return EMBR_HAL_OK;
}

static uint32_t
s_canTakeLost
(
    void *pCtx
)
{
    espIdfCan_t *pHw = (espIdfCan_t *)pCtx;
    return (pHw != NULL) ? embrHalCanRxRingTakeLost(&pHw->rxRing) : 0U;
}

static embrHalCanState_t
s_canGetState
(
    void *pCtx
)
{
    const espIdfCan_t *pHw = (const espIdfCan_t *)pCtx;
    if (pHw == NULL)
    {
        return EMBR_HAL_CAN_STATE_BUS_OFF;
    }
    return (embrHalCanState_t)embrHalAtomicLoadU32Acq(&pHw->state);
}

static embrHalStatus_t
s_canRecover
(
    void *pCtx
)
{
    espIdfCan_t *pHw = (espIdfCan_t *)pCtx;
    if (pHw == NULL || pHw->hal.dev == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    portENTER_CRITICAL(&pHw->hwLock);
    if (twai_hal_check_state_flags(&pHw->hal, TWAI_HAL_STATE_FLAG_BUS_OFF))
    {
        twai_hal_start_bus_recovery(&pHw->hal);
    }
    portEXIT_CRITICAL(&pHw->hwLock);
    return EMBR_HAL_OK;
}

static void
s_canStop
(
    void *pCtx
)
{
    espIdfCan_t *pHw = (espIdfCan_t *)pCtx;
    if (pHw == NULL || pHw->hal.dev == NULL)
    {
        return;
    }
    if (pHw->intr != NULL)
    {
        (void)esp_intr_disable(pHw->intr);
    }
    portENTER_CRITICAL(&pHw->hwLock);
    twai_hal_stop(&pHw->hal);
    twai_ll_set_enabled_intrs(pHw->hal.dev, 0U);
    portEXIT_CRITICAL(&pHw->hwLock);
    // Wait for any ISR already executing on the other core to finish callbacks.
    embrHalCanIrqGateStop(&pHw->gate);
    if (pHw->intr != NULL)
    {
        (void)esp_intr_free(pHw->intr);
        pHw->intr = NULL;
    }
}
