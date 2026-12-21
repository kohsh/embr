/**
 * @file stm32_system.c
 * @brief STM32G474CE system init, 170 MHz PLL + Range 1 Boost + HSI48/CRS clock
 *        translation, tick, and halt implementation.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/stm32g4/clock.h>
#include <embr/hal/system.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

/* ==== Forward Declarations ================================================ */

/** @brief The executable's vector table (the CMSIS start-up file). */
extern const uint32_t g_pfnVectors[];

static uint32_t s_mapPllM(uint32_t pllM);
static uint32_t s_mapPllP(uint32_t pllP);
static uint32_t s_mapPllQ(uint32_t pllQ);
static uint32_t s_mapPllR(uint32_t pllR);
static uint32_t s_mapAhbDiv(uint32_t div);
static uint32_t s_mapApbDiv(uint32_t div);
static uint32_t s_mapFlashLatency(uint32_t waitStates);

/* ==== Public Function Implementations ===================================== */

bool
embrHalSystemInit
(
    void
)
{
    /* Linked at the start of flash or into a bootloader's app slot: take
     * this executable's interrupts either way. */
    SCB->VTOR = (uint32_t)g_pfnVectors;
    __DSB();
    __ISB();

    if (HAL_Init() != HAL_OK)
    {
        return false;
    }
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
    return true;
}

bool
embrHalSystemClockInit
(
    const embrHalClockConfig_t *pCfg
)
{
    if (pCfg == NULL)
    {
        return false;
    }

    static const embrHalStm32ClockConfig_t kDefaultHsiClock = {
        .pllM            = 4U,
        .pllN            = 85U,
        .pllP            = 2U,
        .pllQ            = 2U,
        .pllR            = 2U,
        .ahbDiv          = 1U,
        .apb1Div         = 1U,
        .apb2Div         = 1U,
        .flashWaitStates = 4U,
        .voltageScale    = 1U,
        .bUseHsi48Usb    = true,
    };

    const bool                       bUseHse = (pCfg->pBackendConfig != NULL);
    const embrHalStm32ClockConfig_t *pStm32 =
        bUseHse ? (const embrHalStm32ClockConfig_t *)pCfg->pBackendConfig
                : &kDefaultHsiClock;

    RCC_OscInitTypeDef rccOscInit = {0};
    RCC_ClkInitTypeDef rccClkInit = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    const uint32_t targetHz =
        (pCfg->sysClkHz != 0U) ? pCfg->sysClkHz : 170000000UL;
    uint32_t vScale = PWR_REGULATOR_VOLTAGE_SCALE1;
    if (pStm32->voltageScale == 2U)
    {
        vScale = PWR_REGULATOR_VOLTAGE_SCALE2;
    }
    else if (targetHz > 150000000UL)
    {
        vScale = PWR_REGULATOR_VOLTAGE_SCALE1_BOOST;
    }
    if (HAL_PWREx_ControlVoltageScaling(vScale) != HAL_OK)
    {
        return false;
    }

    if (bUseHse)
    {
        rccOscInit.OscillatorType = RCC_OSCILLATORTYPE_HSE;
        rccOscInit.HSEState       = RCC_HSE_ON;
        rccOscInit.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    }
    else
    {
        rccOscInit.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
        rccOscInit.HSIState            = RCC_HSI_ON;
        rccOscInit.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
        rccOscInit.PLL.PLLSource       = RCC_PLLSOURCE_HSI;
    }

    if (pStm32->bUseHsi48Usb)
    {
        rccOscInit.OscillatorType |= RCC_OSCILLATORTYPE_HSI48;
        rccOscInit.HSI48State      = RCC_HSI48_ON;
    }

    rccOscInit.PLL.PLLState = RCC_PLL_ON;
    rccOscInit.PLL.PLLM     = s_mapPllM(pStm32->pllM);
    rccOscInit.PLL.PLLN     = pStm32->pllN;
    rccOscInit.PLL.PLLP = s_mapPllP((pStm32->pllP != 0U) ? pStm32->pllP : 2U);
    rccOscInit.PLL.PLLQ = s_mapPllQ((pStm32->pllQ != 0U) ? pStm32->pllQ : 2U);
    rccOscInit.PLL.PLLR = s_mapPllR((pStm32->pllR != 0U) ? pStm32->pllR : 2U);
    if (HAL_RCC_OscConfig(&rccOscInit) != HAL_OK)
    {
        return false;
    }

    rccClkInit.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    rccClkInit.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    rccClkInit.AHBCLKDivider  = s_mapAhbDiv(pStm32->ahbDiv);
    rccClkInit.APB1CLKDivider = s_mapApbDiv(pStm32->apb1Div);
    rccClkInit.APB2CLKDivider = s_mapApbDiv(pStm32->apb2Div);
    if (HAL_RCC_ClockConfig(
            &rccClkInit, s_mapFlashLatency(pStm32->flashWaitStates)
        ) != HAL_OK)
    {
        return false;
    }

    if (pStm32->bUseHsi48Usb)
    {
        RCC_PeriphCLKInitTypeDef periphClk = {0};
        periphClk.PeriphClockSelection     = RCC_PERIPHCLK_USB;
        periphClk.UsbClockSelection        = RCC_USBCLKSOURCE_HSI48;
        if (HAL_RCCEx_PeriphCLKConfig(&periphClk) != HAL_OK)
        {
            return false;
        }

        __HAL_RCC_CRS_CLK_ENABLE();
        RCC_CRSInitTypeDef crs    = {0};
        crs.Prescaler             = RCC_CRS_SYNC_DIV1;
        crs.Source                = RCC_CRS_SYNC_SOURCE_USB;
        crs.Polarity              = RCC_CRS_SYNC_POLARITY_RISING;
        crs.ReloadValue           = RCC_CRS_RELOADVALUE_DEFAULT;
        crs.ErrorLimitValue       = RCC_CRS_ERRORLIMIT_DEFAULT;
        crs.HSI48CalibrationValue = RCC_CRS_HSI48CALIBRATION_DEFAULT;
        HAL_RCCEx_CRSConfig(&crs);
    }

    return true;
}

uint32_t
embrHalSystemGetTickMs
(
    void
)
{
    return HAL_GetTick();
}

void
embrHalSystemDelayMs
(
    uint32_t ms
)
{
    HAL_Delay(ms);
}

void
embrHalSystemHalt
(
    void
)
{
    __disable_irq();
    while (true)
    {
    }
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_mapPllM
(
    uint32_t pllM
)
{
    return (pllM >= 1U && pllM <= 16U) ? pllM : RCC_PLLM_DIV2;
}

static uint32_t
s_mapPllP
(
    uint32_t pllP
)
{
    return (pllP >= 2U && pllP <= 31U) ? pllP : RCC_PLLP_DIV2;
}

static uint32_t
s_mapPllQ
(
    uint32_t pllQ
)
{
    switch (pllQ)
    {
        case 2U: return RCC_PLLQ_DIV2;
        case 4U: return RCC_PLLQ_DIV4;
        case 6U: return RCC_PLLQ_DIV6;
        case 8U: return RCC_PLLQ_DIV8;
        default: return RCC_PLLQ_DIV2;
    }
}

static uint32_t
s_mapPllR
(
    uint32_t pllR
)
{
    switch (pllR)
    {
        case 2U: return RCC_PLLR_DIV2;
        case 4U: return RCC_PLLR_DIV4;
        case 6U: return RCC_PLLR_DIV6;
        case 8U: return RCC_PLLR_DIV8;
        default: return RCC_PLLR_DIV2;
    }
}

static uint32_t
s_mapAhbDiv
(
    uint32_t div
)
{
    switch (div)
    {
        case 1U: return RCC_SYSCLK_DIV1;
        case 2U: return RCC_SYSCLK_DIV2;
        case 4U: return RCC_SYSCLK_DIV4;
        case 8U: return RCC_SYSCLK_DIV8;
        case 16U: return RCC_SYSCLK_DIV16;
        default: return RCC_SYSCLK_DIV1;
    }
}

static uint32_t
s_mapApbDiv
(
    uint32_t div
)
{
    switch (div)
    {
        case 1U: return RCC_HCLK_DIV1;
        case 2U: return RCC_HCLK_DIV2;
        case 4U: return RCC_HCLK_DIV4;
        case 8U: return RCC_HCLK_DIV8;
        case 16U: return RCC_HCLK_DIV16;
        default: return RCC_HCLK_DIV1;
    }
}

static uint32_t
s_mapFlashLatency
(
    uint32_t waitStates
)
{
    switch (waitStates)
    {
        case 0U: return FLASH_LATENCY_0;
        case 1U: return FLASH_LATENCY_1;
        case 2U: return FLASH_LATENCY_2;
        case 3U: return FLASH_LATENCY_3;
        case 4U: return FLASH_LATENCY_4;
        case 5U: return FLASH_LATENCY_5;
        default: return FLASH_LATENCY_4;
    }
}
