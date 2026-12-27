/**
 * @file adc.c
 * @brief `adc.h` on the RP2350's one ADC: batches by its round robin and DMA.
 */

/* ==== Application Includes ================================================ */
#include "adc_pins.h"

#include "../irq/adc_engine.h"
#include "../irq/chip.h"

/* ==== Library Includes ==================================================== */
#include <hardware/adc.h>
#include <hardware/dma.h>
#include <hardware/irq.h>
#include <pico/time.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define ADC_CLOCK_MHZ     48U
#define ADC_CYCLES        96U /**< For one conversion, sampling included. */
#define ADC_MAX_CYCLES    65535U
#define ADC_FULL_SCALE_MV 3300U
#define ADC_RAW_MASK      0x0FFFU

/* ==== Internal Types ====================================================== */

typedef struct rp2350Adc
{
    embrHalAdcEngine_t engine;
    uint8_t            channels[EMBR_HAL_ADC_MAX_PINS];
    uint32_t           channelMask;
    uint32_t           dma;
    float              clockDivider;
} rp2350Adc_t;

_Static_assert(
    sizeof(rp2350Adc_t) <= EMBR_HAL_ADC_STORAGE_SIZE,
    "EMBR_HAL_ADC_STORAGE_SIZE is too small"
);

/* ==== Static Variables ==================================================== */

static embrHalAdcObj_t *s_pOwner = NULL;
static int              s_dma    = -1; /**< Its channel, once claimed. */

/* ==== Forward Declarations ================================================ */

static void s_setOrder(rp2350Adc_t *pHw, uint8_t count);
static void s_onDmaIrq(void);
static embrHalStatus_t
s_convert(void *pCtx, uint8_t index, uint16_t *pRaw, uint32_t timeoutMs);
static bool s_start(void *pCtx, uint16_t *pRaw, uint32_t samples);
static bool s_isOver(void *pCtx, embrHalStatus_t *pStatus);
static void s_stop(void *pCtx);

/* ==== Static Constants ==================================================== */

static const embrHalAdcPort_t kPort = {
    .pIrq        = &embrHalChipIrqPort,
    .convert     = s_convert,
    .start       = s_start,
    .isOver      = s_isOver,
    .stop        = s_stop,
    .fullScaleMv = ADC_FULL_SCALE_MV,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalAdcCreate
(
    embrHalAdcObj_t          *pObj,
    const embrHalAdcConfig_t *pCfg
)
{
    if (pObj == NULL || !embrHalAdcConfigIsValid(pCfg))
    {
        return false;
    }
    rp2350Adc_t *pHw = (rp2350Adc_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        // A pin named twice: the round robin takes each channel once.
        if (!embrHalRp2350AdcPinToChannel(
                pCfg->unit, pCfg->pPins[i], &pHw->channels[i]
            ) ||
            (pHw->channelMask & (1UL << pHw->channels[i])) != 0U)
        {
            return false;
        }
        pHw->channelMask |= 1UL << pHw->channels[i];
    }

    if (s_dma < 0)
    {
        s_dma = dma_claim_unused_channel(false);
        if (s_dma < 0)
        {
            return false;
        }
    }
    pHw->dma = (uint32_t)s_dma;

    adc_init();
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        adc_gpio_init(embrHalPinNumber(pCfg->pPins[i]));
    }
    // It samples between conversions: a longer pause samples longer.
    uint64_t cycles =
        (((uint64_t)pCfg->sampleNs * ADC_CLOCK_MHZ) + 999U) / 1000U;
    if (cycles > ADC_MAX_CYCLES)
    {
        cycles = ADC_MAX_CYCLES;
    }
    pHw->clockDivider = cycles > ADC_CYCLES ? (float)cycles : 0.0F;

    embrHalAdcEngineBind(pObj, &pHw->engine, &kPort, pHw, pCfg);
    s_setOrder(pHw, pCfg->pinCount);
    if (s_pOwner == NULL)
    {
        irq_add_shared_handler(
            DMA_IRQ_1, s_onDmaIrq,
            PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY
        );
    }
    s_pOwner = pObj;
    dma_channel_set_irq1_enabled(pHw->dma, true);
    irq_set_priority(DMA_IRQ_1, (uint8_t)(pCfg->irqPrio << 4U));
    irq_set_enabled(DMA_IRQ_1, true);
    return true;
}

void
embrHalAdcIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    (void)pObj; // The SDK's vector table calls s_onDmaIrq()
}

void
embrHalAdcDmaIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    if (pObj != NULL && pObj->iface.pCtx != NULL)
    {
        embrHalAdcEngineInterrupt((embrHalAdcEngine_t *)pObj->iface.pCtx);
    }
}

/* ==== Static Function Implementations ===================================== */

/**
 * @brief The round robin goes up from the first pin's channel, and around: says which
 *        of the config's pins that gives.
 */
static void
s_setOrder
(
    rp2350Adc_t *pHw,
    uint8_t      count
)
{
    uint8_t slot = 0U;
    for (uint32_t step = 0U; step < NUM_ADC_CHANNELS; ++step)
    {
        const uint32_t channel = (pHw->channels[0] + step) % NUM_ADC_CHANNELS;
        for (uint8_t i = 0U; i < count; ++i)
        {
            if (pHw->channels[i] == channel)
            {
                pHw->engine.order[slot] = i;
                ++slot;
            }
        }
    }
}

static void
s_onDmaIrq
(
    void
)
{
    embrHalAdcDmaIrqHandler(s_pOwner);
}

static embrHalStatus_t
s_convert
(
    void     *pCtx,
    uint8_t   index,
    uint16_t *pRaw,
    uint32_t  timeoutMs
)
{
    const rp2350Adc_t *pHw     = (const rp2350Adc_t *)pCtx;
    const uint64_t     startUs = time_us_64();
    adc_set_round_robin(0U);
    adc_fifo_setup(false, false, 1U, false, false);
    adc_select_input(pHw->channels[index]);
    if (pHw->clockDivider > 0.0F)
    {
        busy_wait_us_32(((uint32_t)pHw->clockDivider / ADC_CLOCK_MHZ) + 1U);
    }
    hw_set_bits(&adc_hw->cs, ADC_CS_START_ONCE_BITS);
    while ((adc_hw->cs & ADC_CS_READY_BITS) == 0U)
    {
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
            (time_us_64() - startUs) > ((uint64_t)timeoutMs * 1000U))
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
    *pRaw = (uint16_t)(adc_hw->result & ADC_RAW_MASK);
    return EMBR_HAL_OK;
}

static bool
s_start
(
    void     *pCtx,
    uint16_t *pRaw,
    uint32_t  samples
)
{
    const rp2350Adc_t *pHw = (const rp2350Adc_t *)pCtx;
    s_stop(pCtx);
    adc_set_clkdiv(pHw->clockDivider);
    adc_select_input(pHw->channels[0]);
    adc_set_round_robin(pHw->channelMask);
    adc_fifo_setup(true, true, 1U, false, false);

    dma_channel_config config = dma_channel_get_default_config(pHw->dma);
    channel_config_set_transfer_data_size(&config, DMA_SIZE_16);
    channel_config_set_read_increment(&config, false);
    channel_config_set_write_increment(&config, true);
    channel_config_set_dreq(&config, DREQ_ADC);
    dma_channel_configure(
        pHw->dma, &config, pRaw, &adc_hw->fifo, samples, true
    );
    adc_run(true);
    return true;
}

static bool
s_isOver
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    const rp2350Adc_t *pHw = (const rp2350Adc_t *)pCtx;
    if (!dma_channel_get_irq1_status(pHw->dma))
    {
        return false;
    }
    // The ADC has run on since: whatever is in its FIFO is too much, and no error.
    s_stop(pCtx);
    *pStatus = EMBR_HAL_OK;
    return true;
}

static void
s_stop
(
    void *pCtx
)
{
    const rp2350Adc_t *pHw = (const rp2350Adc_t *)pCtx;
    adc_run(false);
    dma_channel_abort(pHw->dma);
    dma_channel_acknowledge_irq1(pHw->dma);
    adc_fifo_drain();
    adc_set_round_robin(0U);
    hw_set_bits(&adc_hw->fcs, ADC_FCS_OVER_BITS | ADC_FCS_UNDER_BITS);
}
