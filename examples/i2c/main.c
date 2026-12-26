/**
 * @file main.c
 * @brief Exercises the I2C controller HAL across all six boards: address
 *        probing (ACK and NACK), blocking and interrupt-driven write/read,
 *        mid-transfer cancel, and 100 transfers chained from the completion
 *        callback.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/i2c.h>
#include <embr/hal/system.h>

/* ==== Constants =========================================================== */

#define PRESENT_ADDR     (0x76U)
#define MISSING_ADDR     (0x77U)
#define REG_CHIP_ID      (0xD0U)
#define REG_CONFIG       (0xF5U)
#define EXPECTED_CHIP_ID (0x60U)
#define I2C_RATE_HZ      (400000U)
#define I2C_IRQ_PRIO     (5U)
#define I2C_TIMEOUT_MS   (50U)
#define CHAIN_COUNT      (100U)

/* ==== Static Variables ==================================================== */

static embrHalI2cObj_t   s_i2c;
static volatile uint32_t s_doneCount   = 0U;
static volatile uint32_t s_lastStatus  = (uint32_t)EMBR_HAL_OK;
static volatile uint32_t s_chainLeft   = 0U;
static volatile uint32_t s_chainErrors = 0U;
static uint8_t           s_asyncTx     = REG_CHIP_ID;
static uint8_t           s_asyncRx     = 0U;

/* ==== Forward Declarations ================================================ */

static void s_doneCb(void *pCtx, embrHalStatus_t status);
static bool s_waitForDone(uint32_t targetCount, uint32_t timeoutMs);

#ifdef EXAMPLE_I2C_STM32_IRQS
void EXAMPLE_I2C_EV_HANDLER(void);
void EXAMPLE_I2C_ER_HANDLER(void);
#endif

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("i2c");

    const embrHalI2cConfig_t cfg = {
        .unit     = EXAMPLE_I2C_UNIT,
        .maxHz    = I2C_RATE_HZ,
        .pinScl   = EXAMPLE_I2C_PIN_SCL,
        .pinSda   = EXAMPLE_I2C_PIN_SDA,
        .bPullUps = true,
        .irqPrio  = I2C_IRQ_PRIO,
        .doneCb   = s_doneCb,
        .pDoneCtx = NULL,
    };
    embrExampleRequire(embrHalI2cCreate(&s_i2c, &cfg), "i2c create");
    const embrHalI2c_t *pBus = &s_i2c.iface;

    // 1. Probe an address that answers and one that doesn't.
    embrExampleRequire(
        embrHalI2cTransfer(
            pBus, PRESENT_ADDR, NULL, 0U, NULL, 0U, I2C_TIMEOUT_MS
        ) == EMBR_HAL_OK,
        "probe present"
    );
    embrExampleRequire(
        embrHalI2cTransfer(
            pBus, MISSING_ADDR, NULL, 0U, NULL, 0U, I2C_TIMEOUT_MS
        ) == EMBR_HAL_NACK,
        "probe missing"
    );

    // 2. Blocking combined write + repeated-start read (chip ID) and register write/read.
    const uint8_t regId = REG_CHIP_ID;
    uint8_t       val   = 0U;
    embrExampleRequire(
        embrHalI2cTransfer(
            pBus, PRESENT_ADDR, &regId, 1U, &val, 1U, I2C_TIMEOUT_MS
        ) == EMBR_HAL_OK,
        "blocking read id"
    );
    embrExamplePrintValue("chip id", val);
    embrExampleRequire(val == EXPECTED_CHIP_ID, "wrong chip id");

    const uint8_t writeCfg[2] = {REG_CONFIG, 0x24U};
    embrExampleRequire(
        embrHalI2cTransfer(
            pBus, PRESENT_ADDR, writeCfg, 2U, NULL, 0U, I2C_TIMEOUT_MS
        ) == EMBR_HAL_OK,
        "blocking write cfg"
    );
    const uint8_t regCfg = REG_CONFIG;
    uint8_t       cfgVal = 0U;
    embrExampleRequire(
        embrHalI2cTransfer(
            pBus, PRESENT_ADDR, &regCfg, 1U, &cfgVal, 1U, I2C_TIMEOUT_MS
        ) == EMBR_HAL_OK,
        "blocking read cfg"
    );
    embrExampleRequire(cfgVal == 0x24U, "cfg readback mismatch");

    // 3. Interrupt-driven write/read (present -> OK, missing -> NACK).
    s_asyncTx = REG_CHIP_ID;
    s_asyncRx = 0U;
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrExampleRequire(
        embrHalI2cStart(pBus, PRESENT_ADDR, &s_asyncTx, 1U, &s_asyncRx, 1U) ==
            EMBR_HAL_OK,
        "async start read"
    );
    embrExampleRequire(s_waitForDone(1U, I2C_TIMEOUT_MS), "async read timeout");
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_lastStatus) == (uint32_t)EMBR_HAL_OK &&
            s_asyncRx == EXPECTED_CHIP_ID,
        "async read value"
    );

    embrExampleRequire(
        embrHalI2cStart(pBus, MISSING_ADDR, NULL, 0U, NULL, 0U) == EMBR_HAL_OK,
        "async start missing"
    );
    embrExampleRequire(s_waitForDone(2U, I2C_TIMEOUT_MS), "async nack timeout");
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_lastStatus) == (uint32_t)EMBR_HAL_NACK,
        "async missing not nack"
    );

    // 4. Cancel in the middle: callback must not run after cancel returns,
    //    and the bus must be free and usable immediately afterwards.
    uint8_t       calBuf[26] = {0U};
    const uint8_t regCal     = 0x88U;
    embrExampleRequire(
        embrHalI2cStart(
            pBus, PRESENT_ADDR, &regCal, 1U, calBuf, (uint16_t)sizeof calBuf
        ) == EMBR_HAL_OK,
        "start before cancel"
    );
    embrHalI2cCancel(pBus);
    const uint32_t countAfterCancel = embrHalAtomicLoadU32Acq(&s_doneCount);
    embrHalSystemDelayMs(5U);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_doneCount) == countAfterCancel,
        "callback ran after cancel"
    );

    val = 0U;
    embrExampleRequire(
        embrHalI2cTransfer(
            pBus, PRESENT_ADDR, &regId, 1U, &val, 1U, I2C_TIMEOUT_MS
        ) == EMBR_HAL_OK &&
            val == EXPECTED_CHIP_ID,
        "bus unusable after cancel"
    );

    // 5. 100 transfers started from the completion callback.
    s_asyncTx = REG_CHIP_ID;
    s_asyncRx = 0U;
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalAtomicStoreU32Rel(&s_chainErrors, 0U);
    embrHalAtomicStoreU32Rel(&s_chainLeft, CHAIN_COUNT);
    embrExampleRequire(
        embrHalI2cStart(pBus, PRESENT_ADDR, &s_asyncTx, 1U, &s_asyncRx, 1U) ==
            EMBR_HAL_OK,
        "chain start"
    );
    embrExampleRequire(
        s_waitForDone(CHAIN_COUNT, 500U), "chain did not finish"
    );
    embrExamplePrintValue(
        "chained transfers", embrHalAtomicLoadU32Acq(&s_doneCount)
    );
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_chainErrors) == 0U, "chain transfer error"
    );

    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_doneCb
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    (void)pCtx;
    embrHalAtomicStoreU32Rel(&s_lastStatus, (uint32_t)status);
    const uint32_t done = embrHalAtomicLoadU32Acq(&s_doneCount) + 1U;
    embrHalAtomicStoreU32Rel(&s_doneCount, done);

    const uint32_t left = embrHalAtomicLoadU32Acq(&s_chainLeft);
    if (left > 0U)
    {
        if (status != EMBR_HAL_OK || s_asyncRx != EXPECTED_CHIP_ID)
        {
            embrHalAtomicStoreU32Rel(
                &s_chainErrors, embrHalAtomicLoadU32Acq(&s_chainErrors) + 1U
            );
        }
        const uint32_t nextLeft = left - 1U;
        embrHalAtomicStoreU32Rel(&s_chainLeft, nextLeft);
        if (nextLeft > 0U)
        {
            s_asyncRx = 0U;
            if (embrHalI2cStart(
                    &s_i2c.iface, PRESENT_ADDR, &s_asyncTx, 1U, &s_asyncRx, 1U
                ) != EMBR_HAL_OK)
            {
                embrHalAtomicStoreU32Rel(
                    &s_chainErrors, embrHalAtomicLoadU32Acq(&s_chainErrors) + 1U
                );
            }
        }
    }
}

static bool
s_waitForDone
(
    uint32_t targetCount,
    uint32_t timeoutMs
)
{
    const uint32_t start = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_doneCount) < targetCount)
    {
        if ((embrHalSystemGetTickMs() - start) >= timeoutMs)
        {
            return false;
        }
    }
    return true;
}

#ifdef EXAMPLE_I2C_STM32_IRQS
void
EXAMPLE_I2C_EV_HANDLER
(
    void
)
{
    embrHalI2cIrqHandler(&s_i2c);
}

void
EXAMPLE_I2C_ER_HANDLER
(
    void
)
{
    embrHalI2cIrqHandler(&s_i2c);
}
#endif
