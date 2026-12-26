/**
 * @file rng.c
 * @brief ESP32-P4 and ESP32-S3 hardware RNG HAL implementation.
 *
 * Ensures the chip's physical entropy source (SAR ADC noise / RNG clock) is
 * enabled on first use and on recovery, paces reads from `WDEV_RND_REG` per
 * Espressif's sampling limits, and checks every 32-bit word with the portable
 * continuous health test so a stuck generator is reported and recovered.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/lock.h>
#include <embr/hal/rng.h>

/* ==== System Includes ===================================================== */
#include <esp_cpu.h>
#include <esp_private/esp_clk.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <sdkconfig.h>
#include <soc/soc.h>
#include <soc/soc_caps.h>
#include <soc/wdev_reg.h>

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <hal/regi2c_ctrl.h>
#include <soc/apb_saradc_reg.h>
#include <soc/regi2c_saradc.h>
#include <soc/rtc_cntl_reg.h>
#include <soc/sens_reg.h>
#include <soc/system_reg.h>
#elif defined(CONFIG_IDF_TARGET_ESP32P4)
#include <esp_private/regi2c_ctrl.h>
#include <hal/lp_clkrst_ll.h>
#include <soc/adc_reg.h>
#include <soc/hp_sys_clkrst_reg.h>
#include <soc/lp_adc_reg.h>
#include <soc/lpperi_reg.h>
#include <soc/pmu_reg.h>
#include <soc/regi2c_saradc.h>
#endif

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/* Minimum APB cycles between hardware RNG samples (ESP-IDF hw_random.c). */
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define RNG_APB_CYCLE_WAIT (1778U)
#elif defined(CONFIG_IDF_TARGET_ESP32P4)
#define RNG_APB_CYCLE_WAIT (CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ * 14U)
#else
#define RNG_APB_CYCLE_WAIT (16U)
#endif

/* ==== Static Variables ==================================================== */

static bool               s_bReady = false;
static embrHalRngHealth_t s_health;
static uint32_t           s_lastCycle = 0U;
#if EMBR_HAL_THREAD_SAFE
static embrHalLock_t     s_lock;
static volatile uint32_t s_lockReady = 0U;
static portMUX_TYPE      s_lockMux   = portMUX_INITIALIZER_UNLOCKED;
#endif

/* ==== Forward Declarations ================================================ */

static uint32_t        s_nowMs(void);
static void            s_enableEntropySource(void);
static embrHalStatus_t s_rngNextWord(
    void     *pCtx,
    uint32_t *pWord,
    uint32_t  remainingMs
);

/* ==== Public Function Implementations ===================================== */

embrHalStatus_t
embrHalRngFill
(
    void    *pOut,
    size_t   len,
    uint32_t timeoutMs
)
{
    if (pOut == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }

#if EMBR_HAL_THREAD_SAFE
    if (embrHalAtomicLoadU32Acq(&s_lockReady) == 0U)
    {
        portENTER_CRITICAL(&s_lockMux);
        if (s_lockReady == 0U)
        {
            embrHalLockInit(&s_lock);
            embrHalAtomicStoreU32Rel(&s_lockReady, 1U);
        }
        portEXIT_CRITICAL(&s_lockMux);
    }
    if (!embrHalLockTake(&s_lock, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
#endif

    if (!s_bReady)
    {
        s_enableEntropySource();
        s_lastCycle = esp_cpu_get_cycle_count();
        embrHalRngHealthReset(&s_health);
        s_bReady = true;
    }

    const embrHalStatus_t status = embrHalRngFillFromWords(
        pOut, len, timeoutMs, &s_health, s_rngNextWord, NULL, s_nowMs
    );
    if (status == EMBR_HAL_ERROR)
    {
        // Re-enable entropy source and clear health history so the next call recovers.
        s_enableEntropySource();
        embrHalRngHealthReset(&s_health);
    }

#if EMBR_HAL_THREAD_SAFE
    embrHalLockGive(&s_lock);
#endif
    return status;
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_nowMs
(
    void
)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

/**
 * @brief Turns on the chip's SAR ADC / oscillator entropy source so
 *        `WDEV_RND_REG` receives physical noise without requiring Wi-Fi/BT.
 */
static void
s_enableEntropySource
(
    void
)
{
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    SET_PERI_REG_MASK(SYSTEM_WIFI_CLK_EN_REG, SYSTEM_WIFI_CLK_RNG_EN);
    REG_SET_BIT(RTC_CNTL_CLK_CONF_REG, RTC_CNTL_DIG_CLK8M_EN);

    SET_PERI_REG_MASK(SYSTEM_PERIP_CLK_EN0_REG, SYSTEM_APB_SARADC_CLK_EN);
    CLEAR_PERI_REG_MASK(SYSTEM_PERIP_RST_EN0_REG, SYSTEM_APB_SARADC_RST);

    REG_SET_FIELD(APB_SARADC_APB_ADC_CLKM_CONF_REG, APB_SARADC_CLK_SEL, 2U);
    SET_PERI_REG_MASK(APB_SARADC_CTRL_REG, APB_SARADC_SAR_CLK_GATED);
    SET_PERI_REG_MASK(APB_SARADC_APB_ADC_CLKM_CONF_REG, APB_SARADC_CLK_EN);
    REG_SET_FIELD(APB_SARADC_APB_ADC_CLKM_CONF_REG, APB_SARADC_CLKM_DIV_NUM, 3U);
    REG_SET_FIELD(APB_SARADC_CTRL_REG, APB_SARADC_SAR_CLK_DIV, 3U);
    REG_SET_FIELD(APB_SARADC_CTRL2_REG, APB_SARADC_TIMER_TARGET, 70U);

    CLEAR_PERI_REG_MASK(APB_SARADC_CTRL_REG, APB_SARADC_START_FORCE);
    REG_SET_FIELD(SENS_SAR_POWER_XPD_SAR_REG, SENS_FORCE_XPD_SAR, 3U);
    CLEAR_PERI_REG_MASK(APB_SARADC_CTRL2_REG, APB_SARADC_MEAS_NUM_LIMIT);
    REG_SET_FIELD(APB_SARADC_CTRL_REG, APB_SARADC_WORK_MODE, 1U);

    REG_SET_FIELD(APB_SARADC_CTRL_REG, APB_SARADC_SAR2_PATT_LEN, 0U);
    WRITE_PERI_REG(APB_SARADC_SAR2_PATT_TAB1_REG, 0xAFFFFFU);
    REG_SET_FIELD(APB_SARADC_CTRL_REG, APB_SARADC_SAR1_PATT_LEN, 0U);
    WRITE_PERI_REG(APB_SARADC_SAR1_PATT_TAB1_REG, 0xAFFFFFU);

    SET_PERI_REG_MASK(SENS_SAR_MEAS1_MUX_REG, SENS_SAR1_DIG_FORCE);
    CLEAR_PERI_REG_MASK(SENS_SAR_MEAS2_MUX_REG, SENS_SAR2_RTC_FORCE);
    CLEAR_PERI_REG_MASK(
        APB_SARADC_APB_ADC_ARB_CTRL_REG, APB_SARADC_ADC_ARB_GRANT_FORCE
    );
    CLEAR_PERI_REG_MASK(
        APB_SARADC_APB_ADC_ARB_CTRL_REG, APB_SARADC_ADC_ARB_FIX_PRIORITY
    );
    REG_SET_FIELD(APB_SARADC_FILTER_CTRL0_REG, APB_SARADC_FILTER_CHANNEL0, 0xDU);
    REG_SET_FIELD(APB_SARADC_FILTER_CTRL0_REG, APB_SARADC_FILTER_CHANNEL1, 0xDU);

    SET_PERI_REG_MASK(APB_SARADC_CTRL2_REG, APB_SARADC_TIMER_SEL);
    SET_PERI_REG_MASK(APB_SARADC_CTRL2_REG, APB_SARADC_TIMER_EN);

    REGI2C_WRITE_MASK(I2C_SAR_ADC, ADC_SARADC_ENCAL_REF_ADDR, 1U);
    REGI2C_WRITE_MASK(I2C_SAR_ADC, ADC_SARADC_ENT_TSENS_ADDR, 1U);
    REGI2C_WRITE_MASK(I2C_SAR_ADC, ADC_SARADC_ENT_RTC_ADDR, 0U);
    REGI2C_WRITE_MASK(I2C_SAR_ADC, ADC_SARADC_DTEST_RTC_ADDR, 0U);
#elif defined(CONFIG_IDF_TARGET_ESP32P4)
    _lp_clkrst_ll_enable_rng_clock(true);

    SET_PERI_REG_MASK(LPPERI_CLK_EN_REG, LPPERI_CK_EN_LP_ADC);
    SET_PERI_REG_MASK(
        HP_SYS_CLKRST_SOC_CLK_CTRL2_REG, HP_SYS_CLKRST_REG_ADC_APB_CLK_EN
    );
    SET_PERI_REG_MASK(
        HP_SYS_CLKRST_PERI_CLK_CTRL23_REG, HP_SYS_CLKRST_REG_ADC_CLK_EN
    );
    SET_PERI_REG_MASK(RTCADC_MEAS1_MUX_REG, RTCADC_SAR1_DIG_FORCE);
    SET_PERI_REG_MASK(PMU_RF_PWC_REG, PMU_XPD_PERIF_I2C);

    const uint32_t clkDiv = GET_PERI_REG_BITS2(
        HP_SYS_CLKRST_PERI_CLK_CTRL24_REG,
        HP_SYS_CLKRST_REG_ADC_SAR1_CLK_DIV_NUM_M,
        HP_SYS_CLKRST_REG_ADC_SAR1_CLK_DIV_NUM_S
    );
    SET_PERI_REG_MASK(ADC_CTRL_REG_REG, ADC_START_FORCE);
    REGI2C_WRITE_MASK(I2C_SAR_ADC, ADC_SAR1_INITIAL_CODE_HIGH_ADDR, 2166U >> 8U);
    REGI2C_WRITE_MASK(
        I2C_SAR_ADC, ADC_SAR1_INITIAL_CODE_LOW_ADDR, 2166U & 0xFFU
    );

    const uint32_t patt = ((10U << 20U) | (3U << 18U) | (10U << 14U) |
                           (3U << 12U) | (10U << 8U) | (3U << 6U) |
                           (10U << 2U) | 3U);
    WRITE_PERI_REG(ADC_SAR1_PATT_TAB1_REG, patt);
    SET_PERI_REG_BITS(ADC_CTRL_REG_REG, ADC_SAR1_PATT_LEN, 0U, ADC_SAR1_PATT_LEN_S);
    SET_PERI_REG_BITS(
        ADC_CTRL_REG_REG, ADC_XPD_SAR1_FORCE, 3U, ADC_XPD_SAR1_FORCE_S
    );
    SET_PERI_REG_BITS(
        ADC_CTRL_REG_REG, ADC_XPD_SAR2_FORCE, 3U, ADC_XPD_SAR2_FORCE_S
    );
    REGI2C_WRITE_MASK(I2C_SAR_ADC, I2C_SAR_ADC_ENT_VDD_GRP1, 1U);
    REGI2C_WRITE_MASK(I2C_SAR_ADC, I2C_SAR_ADC_DTEST_VDD_GRP1, 0U);

    CLEAR_PERI_REG_MASK(ADC_CTRL_REG_REG, ADC_START_FORCE);
    SET_PERI_REG_MASK(ADC_CTRL2_REG, ADC_TIMER_EN);
    SET_PERI_REG_BITS(
        ADC_CTRL2_REG, ADC_TIMER_TARGET, (clkDiv != 0U ? clkDiv : 1U) * 25U,
        ADC_TIMER_TARGET_S
    );
#endif
}

static embrHalStatus_t
s_rngNextWord
(
    void     *pCtx,
    uint32_t *pWord,
    uint32_t  remainingMs
)
{
    (void)pCtx;
    const uint32_t apbHz   = (uint32_t)esp_clk_apb_freq();
    const uint32_t cpuHz   = (uint32_t)esp_clk_cpu_freq();
    const uint32_t ratio   = (apbHz != 0U) ? (cpuHz / apbHz) : 1U;
    const uint32_t waitCyc = ((ratio != 0U) ? ratio : 1U) * RNG_APB_CYCLE_WAIT;
    const uint32_t startMs = s_nowMs();

    while ((esp_cpu_get_cycle_count() - s_lastCycle) < waitCyc)
    {
        if (remainingMs != EMBR_HAL_WAIT_FOREVER &&
            (s_nowMs() - startMs) >= remainingMs)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
    s_lastCycle = esp_cpu_get_cycle_count();
    *pWord      = REG_READ(WDEV_RND_REG);
    return EMBR_HAL_OK;
}
