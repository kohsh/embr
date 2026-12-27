/**
 * @file adc.c
 * @brief `adc.h` on the ESP32s: single conversions by the RTC's controller, batches by
 *        the digital one, whose timer paces a table of pins, with an interrupt for each
 *        value. The ADC is only taken while it converts: random numbers need it too.
 */

/* ==== Application Includes ================================================ */
#include "adc_pins.h"
#include "intr.h"

#include "../irq/adc_engine.h"
#include "../irq/chip.h"
#include "adc_claim.h"

/* ==== System Includes ===================================================== */
#include <driver/gpio.h>
#include <esp_clk_tree.h>
#include <esp_private/adc_share_hw_ctrl.h>
#include <esp_private/sar_periph_ctrl.h>
#include <esp_timer.h>
#include <hal/adc_ll.h>
#include <soc/interrupts.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define ADC_FULL_SCALE_MV 3300U
#define ADC_RAW_MASK      0x0FFFU
#define ADC_ATTEN         ADC_ATTEN_DB_12 /**< The widest range. */

/** @brief Between two conversions of a batch: 83 kHz is the most the ADC does. */
#define ADC_MIN_PERIOD_NS 12000U
#define ADC_MAX_TICKS     4095U

#if CONFIG_IDF_TARGET_ESP32P4
#define ADC_INTR_SOURCE ETS_ADC_INTR_SOURCE
#elif CONFIG_IDF_TARGET_ESP32S3
#define ADC_INTR_SOURCE ETS_APB_ADC_INTR_SOURCE
#else
#error "no such chip"
#endif

/* ==== Internal Types ====================================================== */

typedef struct espIdfAdc
{
    embrHalAdcEngine_t engine;
    adc_unit_t         unit;
    uint8_t            channels[EMBR_HAL_ADC_MAX_PINS];
    uint32_t           ticks;    /**< Between two conversions of a batch. */
    bool               bRunning; /**< A batch has the ADC. */
    uint16_t          *pNext;
    uint32_t           left;
} espIdfAdc_t;

_Static_assert(
    sizeof(espIdfAdc_t) <= EMBR_HAL_ADC_STORAGE_SIZE,
    "EMBR_HAL_ADC_STORAGE_SIZE is too small"
);

/* ==== Forward Declarations ================================================ */

static bool     s_pinToChannel(uint8_t unit, embrHalPin_t pin, uint8_t *pCh);
static bool     s_openPin(embrHalPin_t pin);
static uint32_t s_ticksFor(uint64_t periodNs);
static void     s_adcIsr(void *pArg);
static void     s_digiSetIntMask(adc_unit_t unit, bool bEnable);
static uint32_t s_digiGetIntSt(void);
static void     s_digiClrInt(uint32_t mask);
static uint16_t s_digiReadData(adc_unit_t unit);
static void     s_power(adc_unit_t unit);
static void s_prepare(const espIdfAdc_t *pHw, adc_ll_controller_t controller);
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

/* ==== Static Variables ==================================================== */

/** @brief Both units have the same interrupt. */
static intr_handle_t    s_intr;
static embrHalAdcObj_t *s_pOwners[SOC_ADC_PERIPH_NUM];

/* ==== Public Function Implementations ===================================== */

bool
embrHalAdcCreate
(
    embrHalAdcObj_t          *pObj,
    const embrHalAdcConfig_t *pCfg
)
{
    if (pObj == NULL || !embrHalAdcConfigIsValid(pCfg) ||
        (pCfg->unit != 1U && pCfg->unit != 2U))
    {
        return false;
    }
    embrHalEspIdfIntrClose(&s_intr);
    espIdfAdc_t *pHw = (espIdfAdc_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->unit = pCfg->unit == 1U ? ADC_UNIT_1 : ADC_UNIT_2;
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        if (!s_pinToChannel(pCfg->unit, pCfg->pPins[i], &pHw->channels[i]) ||
            !s_openPin(pCfg->pPins[i]))
        {
            return false;
        }
    }
    pHw->ticks = s_ticksFor((uint64_t)pCfg->sampleNs + ADC_MIN_PERIOD_NS);

    if (!embrHalEspIdfAdcClaim())
    {
        return false;
    }
    adc_apb_periph_claim();
    sar_periph_ctrl_adc_continuous_power_acquire();
    s_power(pHw->unit);
    adc_calc_hw_calibration_code(pHw->unit, ADC_ATTEN);
    s_digiSetIntMask(pHw->unit, false);
    s_digiClrInt(UINT32_MAX);
    embrHalEspIdfAdcRelease();

    embrHalAdcEngineBind(pObj, &pHw->engine, &kPort, pHw, pCfg);
    s_pOwners[pHw->unit] = pObj;
    return embrHalEspIdfIntrOpen(
        &s_intr, ADC_INTR_SOURCE, embrHalEspIdfIntrFlags(pCfg->irqPrio),
        s_adcIsr, NULL
    );
}

void
embrHalAdcIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    if (pObj != NULL && pObj->iface.pCtx != NULL)
    {
        embrHalAdcEngineInterrupt((embrHalAdcEngine_t *)pObj->iface.pCtx);
    }
}

void
embrHalAdcDmaIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    (void)pObj; // No DMA here
}

/* ==== Static Function Implementations ===================================== */

static bool
s_openPin
(
    embrHalPin_t pin
)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << embrHalPinNumber(pin),
        .mode         = GPIO_MODE_DISABLE,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    return gpio_config(&config) == ESP_OK;
}

/** @brief @p periodNs, rounded up, in ticks of the digital controller's clock. */
static uint32_t
s_ticksFor
(
    uint64_t periodNs
)
{
    uint32_t sourceHz = 0U;
    (void)esp_clk_tree_src_get_freq_hz(
        (soc_module_clk_t)ADC_DIGI_CLK_SRC_DEFAULT,
        ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &sourceHz
    );
    const uint64_t tickHz = sourceHz / (ADC_LL_CLKM_DIV_NUM_DEFAULT + 1U);
    const uint64_t ticks  = ((periodNs * tickHz) + 999999999U) / 1000000000U;
    return ticks < ADC_MAX_TICKS ? (uint32_t)ticks : ADC_MAX_TICKS;
}

static void
s_adcIsr
(
    void *pArg
)
{
    (void)pArg;
    for (size_t i = 0U; i < SOC_ADC_PERIPH_NUM; ++i)
    {
        embrHalAdcIrqHandler(s_pOwners[i]);
    }
}

static bool
s_pinToChannel
(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pCh
)
{
#if CONFIG_IDF_TARGET_ESP32P4
    return embrHalEsp32P4AdcPinToChannel(unit, pin, pCh);
#else
    return embrHalEsp32S3AdcPinToChannel(unit, pin, pCh);
#endif
}

static void
s_digiSetIntMask
(
    adc_unit_t unit,
    bool       bEnable
)
{
    const uint32_t bit = (unit == ADC_UNIT_1) ? (1UL << 31U) : (1UL << 30U);
#if CONFIG_IDF_TARGET_ESP32P4
    if (bEnable)
    {
        ADC.int_ena.val |= bit;
    }
    else
    {
        ADC.int_ena.val &= ~bit;
    }
#else
    if (bEnable)
    {
        APB_SARADC.int_ena.val |= bit;
    }
    else
    {
        APB_SARADC.int_ena.val &= ~bit;
    }
#endif
}

static uint32_t
s_digiGetIntSt
(
    void
)
{
#if CONFIG_IDF_TARGET_ESP32P4
    return ADC.int_st.val;
#else
    return APB_SARADC.int_st.val;
#endif
}

static void
s_digiClrInt
(
    uint32_t mask
)
{
#if CONFIG_IDF_TARGET_ESP32P4
    ADC.int_clr.val = mask;
#else
    APB_SARADC.int_clr.val = mask;
#endif
}

static uint16_t
s_digiReadData
(
    adc_unit_t unit
)
{
#if CONFIG_IDF_TARGET_ESP32P4
    const uint32_t raw = (unit == ADC_UNIT_1) ? ADC.sar1_data_status.val
                                              : ADC.sar2_data_status.val;
#else
    const uint32_t raw = (unit == ADC_UNIT_1)
                             ? APB_SARADC.apb_saradc1_data_status.val
                             : APB_SARADC.apb_saradc2_data_status.val;
#endif
    return (uint16_t)(raw & 0x0FFFU);
}

/** @brief The unit's own power switch, on the chips that have one for each. */
static void
s_power
(
    adc_unit_t unit
)
{
#if ADC_LL_POWER_MANAGE_SUPPORTED
    adc_ll_set_power_manage(unit, ADC_LL_POWER_SW_ON);
#else
    (void)unit; // sar_periph_ctrl_adc_continuous_power_acquire() turned both on
#endif
}

/** @brief All that another user of the ADC may have changed. */
static void
s_prepare
(
    const espIdfAdc_t  *pHw,
    adc_ll_controller_t controller
)
{
    s_power(pHw->unit);
    adc_ll_set_controller(pHw->unit, controller);
    adc_set_hw_calibration_code(pHw->unit, ADC_ATTEN);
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
    const espIdfAdc_t  *pHw     = (const espIdfAdc_t *)pCtx;
    const adc_channel_t channel = (adc_channel_t)pHw->channels[index];
    if (!embrHalEspIdfAdcClaim())
    {
        return EMBR_HAL_BUSY;
    }
    s_prepare(pHw, ADC_LL_CTRL_RTC);
    adc_oneshot_ll_set_output_bits(pHw->unit, ADC_BITWIDTH_12);
    adc_oneshot_ll_output_invert(
        pHw->unit, ADC_LL_DATA_INVERT_DEFAULT(pHw->unit)
    );
    adc_oneshot_ll_set_atten(pHw->unit, channel, ADC_ATTEN);
    adc_oneshot_ll_set_channel(pHw->unit, channel);
    adc_oneshot_ll_clear_event(
        pHw->unit == ADC_UNIT_1 ? ADC_LL_EVENT_ADC1_ONESHOT_DONE
                                : ADC_LL_EVENT_ADC2_ONESHOT_DONE
    );
    adc_oneshot_ll_start(pHw->unit);

    embrHalStatus_t status  = EMBR_HAL_OK;
    const int64_t   startUs = esp_timer_get_time();
    while (!adc_oneshot_ll_get_event(
        pHw->unit == ADC_UNIT_1 ? ADC_LL_EVENT_ADC1_ONESHOT_DONE
                                : ADC_LL_EVENT_ADC2_ONESHOT_DONE
    ))
    {
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
            (esp_timer_get_time() - startUs) > ((int64_t)timeoutMs * 1000))
        {
            status = EMBR_HAL_TIMEOUT;
            break;
        }
    }
    *pRaw = (uint16_t)(adc_oneshot_ll_get_raw_result(pHw->unit) & ADC_RAW_MASK);
    adc_oneshot_ll_disable_channel(pHw->unit);
    embrHalEspIdfAdcRelease();
    return status;
}

static bool
s_start
(
    void     *pCtx,
    uint16_t *pRaw,
    uint32_t  samples
)
{
    espIdfAdc_t *pHw = (espIdfAdc_t *)pCtx;
    if (!embrHalEspIdfAdcClaim())
    {
        return false;
    }
    pHw->bRunning = true;
    pHw->pNext    = pRaw;
    pHw->left     = samples;

    adc_ll_digi_trigger_disable();
    s_prepare(pHw, ADC_LL_CTRL_DIG);
    adc_ll_digi_set_fsm_time(
        ADC_LL_FSM_RSTB_WAIT_DEFAULT, ADC_LL_FSM_START_WAIT_DEFAULT,
        ADC_LL_FSM_STANDBY_WAIT_DEFAULT
    );
    adc_ll_set_sample_cycle(ADC_LL_SAMPLE_CYCLE_DEFAULT);
    adc_ll_digi_set_clk_div(ADC_LL_DIGI_SAR_CLK_DIV_DEFAULT);
    adc_ll_digi_clk_sel(ADC_DIGI_CLK_SRC_DEFAULT);
    adc_ll_digi_controller_clk_div(
        ADC_LL_CLKM_DIV_NUM_DEFAULT, ADC_LL_CLKM_DIV_B_DEFAULT,
        ADC_LL_CLKM_DIV_A_DEFAULT
    );
    adc_ll_digi_set_convert_mode(
        pHw->unit == ADC_UNIT_1 ? ADC_LL_DIGI_CONV_ONLY_ADC1
                                : ADC_LL_DIGI_CONV_ONLY_ADC2
    );
    adc_ll_digi_output_invert(pHw->unit, false);
    adc_ll_digi_convert_limit_enable(false);
    adc_ll_digi_set_pattern_table_len(pHw->unit, pHw->engine.pinCount);
    for (uint8_t i = 0U; i < pHw->engine.pinCount; ++i)
    {
        const adc_digi_pattern_config_t pattern = {
            .atten     = (uint8_t)ADC_ATTEN,
            .channel   = pHw->channels[i],
            .unit      = (uint8_t)pHw->unit,
            .bit_width = (uint8_t)ADC_BITWIDTH_12,
        };
        adc_ll_digi_set_pattern_table(pHw->unit, i, pattern);
    }
    adc_ll_digi_clear_pattern_table(pHw->unit);
    adc_ll_digi_set_trigger_interval(pHw->ticks);
    s_digiClrInt(UINT32_MAX);
    s_digiSetIntMask(pHw->unit, true);
    adc_ll_digi_trigger_enable();
    return true;
}

static bool
s_isOver
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    espIdfAdc_t   *pHw  = (espIdfAdc_t *)pCtx;
    const uint32_t mask = pHw->unit == ADC_UNIT_1 ? (1UL << 31U) : (1UL << 30U);
    if ((s_digiGetIntSt() & mask) == 0U)
    {
        return false;
    }
    s_digiClrInt(mask);
    *pHw->pNext = s_digiReadData(pHw->unit);
    pHw->pNext++;
    pHw->left--;
    if (pHw->left != 0U)
    {
        return false;
    }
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
    espIdfAdc_t *pHw = (espIdfAdc_t *)pCtx;
    if (!pHw->bRunning)
    {
        return; // Somebody else may have the ADC
    }
    pHw->bRunning = false;
    adc_ll_digi_trigger_disable();
    s_digiSetIntMask(pHw->unit, false);
    s_digiClrInt(UINT32_MAX);
    embrHalEspIdfAdcRelease();
}
