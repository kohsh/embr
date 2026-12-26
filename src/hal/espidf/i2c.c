/**
 * @file i2c.c
 * @brief ESP-IDF I2C controller HAL implementation for ESP32-P4 and ESP32-S3
 *        (uses ESP-IDF's `i2c_hal` / `i2c_ll`, zero heap, opaque handle).
 */

/* ==== Application Includes ================================================ */
#include "pin_route.h"

#include <embr/hal/i2c.h>
#include <embr/hal/i2c_fsm.h>

/* ==== System Includes ===================================================== */
#include <driver/gpio.h>
#include <esp_intr_alloc.h>
#include <esp_private/periph_ctrl.h>
#include <esp_rom_gpio.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <hal/clk_tree_hal.h>
#include <hal/i2c_hal.h>
#include <hal/i2c_ll.h>
#include <soc/i2c_periph.h>
#include <soc/i2c_reg.h>
#include <soc/io_mux_reg.h>
#include <soc/soc_caps.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define ESPIDF_I2C_RECOVER_PULSES (9U)
#define ESPIDF_I2C_FIFO_DEPTH     (32U)
#define ESPIDF_I2C_IRQ_MASK                                                    \
    ((uint32_t)I2C_END_DETECT_INT_ENA_M |                                      \
     (uint32_t)I2C_TRANS_COMPLETE_INT_ENA_M | (uint32_t)I2C_NACK_INT_ENA_M |   \
     (uint32_t)I2C_ARBITRATION_LOST_INT_ENA_M |                                \
     (uint32_t)I2C_TIME_OUT_INT_ENA_M)

/* ==== Internal Types ====================================================== */

typedef struct espIdfI2c
{
    int               port;
    i2c_hal_context_t hal;
    intr_handle_t     intr;
    portMUX_TYPE      mux;
    embrHalI2cFsm_t   fsm;
    bool              bAddrSent;
    uint16_t          rxPending;
} espIdfI2c_t;

_Static_assert(
    sizeof(espIdfI2c_t) <= EMBR_HAL_I2C_STORAGE_SIZE,
    "EMBR_HAL_I2C_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(espIdfI2c_t) <= 8U,
    "espIdfI2c_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalI2cObj_t, storage) % 8U) == 0U,
    "embrHalI2cObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static int  s_intrFlags(uint32_t irqPrio);
static void s_recoverAndRoutePins(
    int        port,
    gpio_num_t sclPin,
    gpio_num_t sdaPin,
    bool       bPullUps
);
static void            s_configureTiming(i2c_dev_t *pDev, uint32_t maxHz);
static void            s_resetFsm(i2c_dev_t *pDev);
static void            s_i2cIsr(void *pArg);
static void            s_queueChunkLocked(espIdfI2c_t *pHw);
static void            s_drainRxChunkLocked(espIdfI2c_t *pHw);
static embrHalStatus_t s_i2cTransfer(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen,
    uint32_t       timeoutMs
);
static embrHalStatus_t s_i2cStart(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen
);
static void s_i2cCancel(void *pCtx);

/* ==== Static Constants ==================================================== */

static const embrHalI2cOps_t espIdfI2cOps = {
    .transfer = s_i2cTransfer,
    .start    = s_i2cStart,
    .cancel   = s_i2cCancel,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalI2cCreate
(
    embrHalI2cObj_t          *pObj,
    const embrHalI2cConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL || pCfg->unit >= 2U || pCfg->maxHz == 0U ||
        pCfg->maxHz > EMBR_HAL_I2C_FAST_PLUS_MAX_HZ ||
        !embrHalEspIdfPinIsValid(pCfg->pinScl) ||
        !embrHalEspIdfPinIsValid(pCfg->pinSda))
    {
        return false;
    }

    const int        port   = (int)pCfg->unit;
    const gpio_num_t sclPin = (gpio_num_t)embrHalPinNumber(pCfg->pinScl);
    const gpio_num_t sdaPin = (gpio_num_t)embrHalPinNumber(pCfg->pinSda);

    s_recoverAndRoutePins(port, sclPin, sdaPin, pCfg->bPullUps);

    espIdfI2c_t *pHw = (espIdfI2c_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->port = port;
    pHw->mux  = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    embrHalI2cFsmInit(&pHw->fsm, pCfg->doneCb, pCfg->pDoneCtx);

    PERIPH_RCC_ATOMIC()
    {
        i2c_ll_enable_bus_clock(port, true);
        i2c_ll_reset_register(port);
        i2c_hal_init(&pHw->hal, port);
        i2c_ll_set_source_clk(pHw->hal.dev, I2C_CLK_SRC_XTAL);
    }

    i2c_hal_master_init(&pHw->hal);
    s_configureTiming(pHw->hal.dev, pCfg->maxHz);
    i2c_ll_disable_intr_mask(pHw->hal.dev, UINT32_MAX);
    i2c_ll_clear_intr_mask(pHw->hal.dev, UINT32_MAX);
    i2c_ll_update(pHw->hal.dev);

    if (esp_intr_alloc(
            i2c_periph_signal[port].irq, s_intrFlags(pCfg->irqPrio), s_i2cIsr,
            pObj, &pHw->intr
        ) != ESP_OK)
    {
        return false;
    }

    pObj->iface.pOps = &espIdfI2cOps;
    pObj->iface.pCtx = pHw;
    EMBR_HAL_LOCK_BIND(pObj);
    return true;
}

void
embrHalI2cIrqHandler
(
    embrHalI2cObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    espIdfI2c_t *pHw = (espIdfI2c_t *)pObj->iface.pCtx;
    if (pHw->hal.dev == NULL)
    {
        return;
    }

    i2c_dev_t             *pDev    = pHw->hal.dev;
    embrHalI2cCompletion_t done    = {0};
    bool                   bInvoke = false;

    portENTER_CRITICAL_SAFE(&pHw->mux);
    embrHalI2cFsmLock(&pHw->fsm);
    uint32_t status = 0U;
    i2c_ll_get_intr_mask(pDev, &status);
    i2c_ll_clear_intr_mask(pDev, status);

    if (pHw->fsm.mode != EMBR_HAL_I2C_MODE_ACTIVE)
    {
        i2c_ll_disable_intr_mask(pDev, UINT32_MAX);
    }
    else if ((status & (uint32_t)I2C_NACK_INT_ST_M) != 0U)
    {
        i2c_ll_disable_intr_mask(pDev, UINT32_MAX);
        s_resetFsm(pDev);
        bInvoke = embrHalI2cFsmIsrFinishLocked(&pHw->fsm, EMBR_HAL_NACK, &done);
    }
    else if ((status & ((uint32_t)I2C_ARBITRATION_LOST_INT_ST_M |
                        (uint32_t)I2C_TIME_OUT_INT_ST_M)) != 0U)
    {
        i2c_ll_disable_intr_mask(pDev, UINT32_MAX);
        s_resetFsm(pDev);
        bInvoke =
            embrHalI2cFsmIsrFinishLocked(&pHw->fsm, EMBR_HAL_ERROR, &done);
    }
    else if ((status & (uint32_t)I2C_TRANS_COMPLETE_INT_ST_M) != 0U)
    {
        s_drainRxChunkLocked(pHw);
        i2c_ll_disable_intr_mask(pDev, UINT32_MAX);
        bInvoke = embrHalI2cFsmIsrFinishLocked(&pHw->fsm, EMBR_HAL_OK, &done);
    }
    else if ((status & (uint32_t)I2C_END_DETECT_INT_ST_M) != 0U)
    {
        s_drainRxChunkLocked(pHw);
        s_queueChunkLocked(pHw);
    }
    embrHalI2cFsmUnlock(&pHw->fsm);
    portEXIT_CRITICAL_SAFE(&pHw->mux);

    if (bInvoke && done.cb != NULL)
    {
        done.cb(done.pCtx, done.status);
        portENTER_CRITICAL_SAFE(&pHw->mux);
        embrHalI2cFsmLock(&pHw->fsm);
        embrHalI2cFsmIsrAfterCbLocked(&pHw->fsm);
        embrHalI2cFsmUnlock(&pHw->fsm);
        portEXIT_CRITICAL_SAFE(&pHw->mux);
    }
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

static void
s_recoverAndRoutePins
(
    int        port,
    gpio_num_t sclPin,
    gpio_num_t sdaPin,
    bool       bPullUps
)
{
    const gpio_config_t odCfg = {
        .pin_bit_mask = (1ULL << (uint32_t)sclPin) | (1ULL << (uint32_t)sdaPin),
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en   = bPullUps ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&odCfg);
    (void)gpio_set_level(sclPin, 1U);
    (void)gpio_set_level(sdaPin, 1U);
    esp_rom_delay_us(5U);

    if (gpio_get_level(sdaPin) == 0)
    {
        for (uint32_t i = 0U; i < ESPIDF_I2C_RECOVER_PULSES; ++i)
        {
            (void)gpio_set_level(sclPin, 0U);
            esp_rom_delay_us(5U);
            (void)gpio_set_level(sclPin, 1U);
            esp_rom_delay_us(5U);
            if (gpio_get_level(sdaPin) != 0)
            {
                break;
            }
        }
        (void)gpio_set_level(sclPin, 0U);
        esp_rom_delay_us(5U);
        (void)gpio_set_level(sdaPin, 0U);
        esp_rom_delay_us(5U);
        (void)gpio_set_level(sclPin, 1U);
        esp_rom_delay_us(5U);
        (void)gpio_set_level(sdaPin, 1U);
        esp_rom_delay_us(5U);
    }

    // Route open-drain pins through the GPIO matrix to the I2C controller.
    // gpio_config() above already selected PIN_FUNC_GPIO and open-drain mode.
    esp_rom_gpio_connect_out_signal(
        sdaPin, i2c_periph_signal[port].sda_out_sig, false, false
    );
    esp_rom_gpio_connect_in_signal(
        sdaPin, i2c_periph_signal[port].sda_in_sig, false
    );
    esp_rom_gpio_connect_out_signal(
        sclPin, i2c_periph_signal[port].scl_out_sig, false, false
    );
    esp_rom_gpio_connect_in_signal(
        sclPin, i2c_periph_signal[port].scl_in_sig, false
    );
}

static void
s_configureTiming
(
    i2c_dev_t *pDev,
    uint32_t   maxHz
)
{
    const uint32_t       srcHz = clk_hal_xtal_get_freq_mhz() * 1000000U;
    i2c_hal_clk_config_t cal   = {0};
    i2c_ll_master_cal_bus_clk(srcHz, maxHz, &cal);

    // Guarantee actual SCL never exceeds maxHz even when srcHz / (2*maxHz) rounds down.
    while (cal.clkm_div > 0U)
    {
        const uint64_t denom = (uint64_t)cal.clkm_div *
                               ((uint64_t)cal.scl_low + (uint64_t)cal.scl_high +
                                (uint64_t)cal.scl_wait_high);
        if (denom > 0ULL && ((uint64_t)srcHz / denom) <= (uint64_t)maxHz)
        {
            break;
        }
        cal.scl_low++;
    }

    PERIPH_RCC_ATOMIC()
    {
        i2c_ll_master_set_bus_timing(pDev, &cal);
    }
}

static void
s_resetFsm
(
    i2c_dev_t *pDev
)
{
    i2c_ll_txfifo_rst(pDev);
    i2c_ll_rxfifo_rst(pDev);
    i2c_ll_master_fsm_rst(pDev);
    i2c_ll_clear_intr_mask(pDev, UINT32_MAX);
}

static void
s_i2cIsr
(
    void *pArg
)
{
    embrHalI2cIrqHandler((embrHalI2cObj_t *)pArg);
}

static void
s_drainRxChunkLocked
(
    espIdfI2c_t *pHw
)
{
    if (pHw->rxPending == 0U)
    {
        return;
    }
    uint32_t avail = 0U;
    i2c_ll_get_rxfifo_cnt(pHw->hal.dev, &avail);
    uint16_t count = pHw->rxPending;
    if ((uint32_t)count > avail)
    {
        count = (uint16_t)avail;
    }
    if (count > 0U && (pHw->fsm.rxPos + count) <= pHw->fsm.rxLen)
    {
        i2c_ll_read_rxfifo(
            pHw->hal.dev, &pHw->fsm.pRx[pHw->fsm.rxPos], (uint8_t)count
        );
        pHw->fsm.rxPos = (uint16_t)(pHw->fsm.rxPos + count);
    }
    pHw->rxPending = 0U;
}

static void
s_queueChunkLocked
(
    espIdfI2c_t *pHw
)
{
    i2c_dev_t       *pDev = pHw->hal.dev;
    embrHalI2cFsm_t *pFsm = &pHw->fsm;
    int              idx  = 0;

    i2c_ll_txfifo_rst(pDev);
    i2c_ll_rxfifo_rst(pDev);

    if (pFsm->phase == EMBR_HAL_I2C_PHASE_PROBE)
    {
        const uint8_t addr = (uint8_t)(pFsm->address7 << 1U);
        i2c_ll_write_txfifo(pDev, &addr, 1U);
        const i2c_ll_hw_cmd_t cmdStart = {.op_code = I2C_LL_CMD_RESTART};
        const i2c_ll_hw_cmd_t cmdWrite = {
            .byte_num = 1U, .ack_en = 1U, .op_code = I2C_LL_CMD_WRITE};
        const i2c_ll_hw_cmd_t cmdStop = {.op_code = I2C_LL_CMD_STOP};
        i2c_ll_master_write_cmd_reg(pDev, cmdStart, idx++);
        i2c_ll_master_write_cmd_reg(pDev, cmdWrite, idx++);
        i2c_ll_master_write_cmd_reg(pDev, cmdStop, idx++);
        i2c_hal_master_trans_start(&pHw->hal);
        return;
    }

    if (pFsm->phase == EMBR_HAL_I2C_PHASE_TX)
    {
        const uint16_t rem    = (uint16_t)(pFsm->txLen - pFsm->txPos);
        const uint16_t maxPay = pHw->bAddrSent
                                    ? (uint16_t)ESPIDF_I2C_FIFO_DEPTH
                                    : (uint16_t)(ESPIDF_I2C_FIFO_DEPTH - 1U);
        const uint16_t chunk  = (rem > maxPay) ? maxPay : rem;
        uint8_t        total  = (uint8_t)chunk;

        if (!pHw->bAddrSent)
        {
            const uint8_t addr = (uint8_t)(pFsm->address7 << 1U);
            i2c_ll_write_txfifo(pDev, &addr, 1U);
            const i2c_ll_hw_cmd_t cmdStart = {.op_code = I2C_LL_CMD_RESTART};
            i2c_ll_master_write_cmd_reg(pDev, cmdStart, idx++);
            pHw->bAddrSent = true;
            total++;
        }
        if (chunk > 0U)
        {
            i2c_ll_write_txfifo(pDev, &pFsm->pTx[pFsm->txPos], (uint8_t)chunk);
            pFsm->txPos = (uint16_t)(pFsm->txPos + chunk);
        }
        const i2c_ll_hw_cmd_t cmdWrite = {
            .byte_num = total, .ack_en = 1U, .op_code = I2C_LL_CMD_WRITE};
        i2c_ll_master_write_cmd_reg(pDev, cmdWrite, idx++);

        if (pFsm->txPos == pFsm->txLen)
        {
            if (pFsm->rxLen > 0U)
            {
                pFsm->phase                  = EMBR_HAL_I2C_PHASE_RX;
                pHw->bAddrSent               = false;
                const i2c_ll_hw_cmd_t cmdEnd = {.op_code = I2C_LL_CMD_END};
                i2c_ll_master_write_cmd_reg(pDev, cmdEnd, idx++);
            }
            else
            {
                const i2c_ll_hw_cmd_t cmdStop = {.op_code = I2C_LL_CMD_STOP};
                i2c_ll_master_write_cmd_reg(pDev, cmdStop, idx++);
            }
        }
        else
        {
            const i2c_ll_hw_cmd_t cmdEnd = {.op_code = I2C_LL_CMD_END};
            i2c_ll_master_write_cmd_reg(pDev, cmdEnd, idx++);
        }
        i2c_hal_master_trans_start(&pHw->hal);
        return;
    }

    // RX phase.
    const uint16_t rem = (uint16_t)(pFsm->rxLen - pFsm->rxPos);
    const uint16_t chunk =
        (rem > ESPIDF_I2C_FIFO_DEPTH) ? (uint16_t)ESPIDF_I2C_FIFO_DEPTH : rem;
    const bool bLast = (chunk == rem);

    if (!pHw->bAddrSent)
    {
        const uint8_t addr = (uint8_t)(((uint32_t)pFsm->address7 << 1U) | 1U);
        i2c_ll_write_txfifo(pDev, &addr, 1U);
        const i2c_ll_hw_cmd_t cmdStart = {.op_code = I2C_LL_CMD_RESTART};
        const i2c_ll_hw_cmd_t cmdWrite = {
            .byte_num = 1U, .ack_en = 1U, .op_code = I2C_LL_CMD_WRITE};
        i2c_ll_master_write_cmd_reg(pDev, cmdStart, idx++);
        i2c_ll_master_write_cmd_reg(pDev, cmdWrite, idx++);
        pHw->bAddrSent = true;
    }

    if (bLast)
    {
        if (chunk > 1U)
        {
            const i2c_ll_hw_cmd_t cmdReadAck = {
                .byte_num = (uint8_t)(chunk - 1U),
                .ack_val  = 0U,
                .op_code  = I2C_LL_CMD_READ,
            };
            i2c_ll_master_write_cmd_reg(pDev, cmdReadAck, idx++);
        }
        const i2c_ll_hw_cmd_t cmdReadNack = {
            .byte_num = 1U,
            .ack_val  = 1U,
            .op_code  = I2C_LL_CMD_READ,
        };
        const i2c_ll_hw_cmd_t cmdStop = {.op_code = I2C_LL_CMD_STOP};
        i2c_ll_master_write_cmd_reg(pDev, cmdReadNack, idx++);
        i2c_ll_master_write_cmd_reg(pDev, cmdStop, idx++);
    }
    else
    {
        const i2c_ll_hw_cmd_t cmdRead = {
            .byte_num = (uint8_t)chunk,
            .ack_val  = 0U,
            .op_code  = I2C_LL_CMD_READ,
        };
        const i2c_ll_hw_cmd_t cmdEnd = {.op_code = I2C_LL_CMD_END};
        i2c_ll_master_write_cmd_reg(pDev, cmdRead, idx++);
        i2c_ll_master_write_cmd_reg(pDev, cmdEnd, idx++);
    }

    pHw->rxPending = chunk;
    i2c_hal_master_trans_start(&pHw->hal);
}

static embrHalStatus_t
s_i2cTransfer
(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen,
    uint32_t       timeoutMs
)
{
    espIdfI2c_t *pHw = (espIdfI2c_t *)pCtx;
    if (pHw == NULL || pHw->hal.dev == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    portENTER_CRITICAL_SAFE(&pHw->mux);
    embrHalI2cFsmLock(&pHw->fsm);
    embrHalStatus_t status = embrHalI2cFsmBeginBlockingLocked(&pHw->fsm);
    if (status == EMBR_HAL_OK)
    {
        pHw->fsm.address7 = address7;
        pHw->fsm.pTx      = pTx;
        pHw->fsm.txLen    = txLen;
        pHw->fsm.txPos    = 0U;
        pHw->fsm.pRx      = pRx;
        pHw->fsm.rxLen    = rxLen;
        pHw->fsm.rxPos    = 0U;
        pHw->fsm.phase    = (txLen > 0U)   ? EMBR_HAL_I2C_PHASE_TX
                            : (rxLen > 0U) ? EMBR_HAL_I2C_PHASE_RX
                                           : EMBR_HAL_I2C_PHASE_PROBE;
        pHw->bAddrSent    = false;
        pHw->rxPending    = 0U;
        i2c_ll_disable_intr_mask(pHw->hal.dev, UINT32_MAX);
        i2c_ll_clear_intr_mask(pHw->hal.dev, UINT32_MAX);
    }
    embrHalI2cFsmUnlock(&pHw->fsm);
    portEXIT_CRITICAL_SAFE(&pHw->mux);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    i2c_dev_t    *pDev    = pHw->hal.dev;
    const int64_t startUs = esp_timer_get_time();

    s_queueChunkLocked(pHw);
    for (;;)
    {
        const uint32_t raw = pDev->int_raw.val;
        if ((raw & (uint32_t)I2C_NACK_INT_RAW_M) != 0U)
        {
            s_resetFsm(pDev);
            status = EMBR_HAL_NACK;
            break;
        }
        if ((raw & (uint32_t)I2C_ARBITRATION_LOST_INT_RAW_M) != 0U)
        {
            s_resetFsm(pDev);
            status = EMBR_HAL_ERROR;
            break;
        }
        if ((raw & (uint32_t)I2C_TIME_OUT_INT_RAW_M) != 0U)
        {
            s_resetFsm(pDev);
            status = EMBR_HAL_TIMEOUT;
            break;
        }
        if ((raw & (uint32_t)I2C_TRANS_COMPLETE_INT_RAW_M) != 0U)
        {
            s_drainRxChunkLocked(pHw);
            i2c_ll_clear_intr_mask(pDev, UINT32_MAX);
            status = EMBR_HAL_OK;
            break;
        }
        if ((raw & (uint32_t)I2C_END_DETECT_INT_RAW_M) != 0U)
        {
            i2c_ll_clear_intr_mask(pDev, (uint32_t)I2C_END_DETECT_INT_CLR_M);
            s_drainRxChunkLocked(pHw);
            s_queueChunkLocked(pHw);
            continue;
        }
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
            (esp_timer_get_time() - startUs) >= ((int64_t)timeoutMs * 1000LL))
        {
            s_resetFsm(pDev);
            status = EMBR_HAL_TIMEOUT;
            break;
        }
    }

    portENTER_CRITICAL_SAFE(&pHw->mux);
    embrHalI2cFsmLock(&pHw->fsm);
    embrHalI2cFsmEndBlockingLocked(&pHw->fsm);
    embrHalI2cFsmUnlock(&pHw->fsm);
    portEXIT_CRITICAL_SAFE(&pHw->mux);
    return status;
}

static embrHalStatus_t
s_i2cStart
(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen
)
{
    espIdfI2c_t *pHw = (espIdfI2c_t *)pCtx;
    if (pHw == NULL || pHw->hal.dev == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    portENTER_CRITICAL_SAFE(&pHw->mux);
    embrHalI2cFsmLock(&pHw->fsm);
    const embrHalStatus_t status = embrHalI2cFsmBeginAsyncLocked(
        &pHw->fsm, address7, pTx, txLen, pRx, rxLen
    );
    if (status == EMBR_HAL_OK)
    {
        pHw->bAddrSent = false;
        pHw->rxPending = 0U;
        i2c_ll_clear_intr_mask(pHw->hal.dev, UINT32_MAX);
        i2c_ll_enable_intr_mask(pHw->hal.dev, ESPIDF_I2C_IRQ_MASK);
        s_queueChunkLocked(pHw);
    }
    embrHalI2cFsmUnlock(&pHw->fsm);
    portEXIT_CRITICAL_SAFE(&pHw->mux);
    return status;
}

static void
s_i2cCancel
(
    void *pCtx
)
{
    espIdfI2c_t *pHw = (espIdfI2c_t *)pCtx;
    if (pHw == NULL || pHw->hal.dev == NULL)
    {
        return;
    }

    portENTER_CRITICAL_SAFE(&pHw->mux);
    embrHalI2cFsmLock(&pHw->fsm);
    embrHalI2cFsmBeginCancelLocked(&pHw->fsm);
    i2c_ll_disable_intr_mask(pHw->hal.dev, UINT32_MAX);
    s_resetFsm(pHw->hal.dev);
    while (embrHalI2cFsmIsCallbackActiveLocked(&pHw->fsm))
    {
        embrHalI2cFsmUnlock(&pHw->fsm);
        portEXIT_CRITICAL_SAFE(&pHw->mux);
        portENTER_CRITICAL_SAFE(&pHw->mux);
        embrHalI2cFsmLock(&pHw->fsm);
    }
    embrHalI2cFsmEndCancelLocked(&pHw->fsm);
    embrHalI2cFsmUnlock(&pHw->fsm);
    portEXIT_CRITICAL_SAFE(&pHw->mux);
}
