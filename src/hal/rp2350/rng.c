/**
 * @file rng.c
 * @brief RP2350 hardware TRNG HAL implementation (RP2350 Datasheet §12.12).
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/lock.h>
#include <embr/hal/rng.h>

/* ==== System Includes ===================================================== */
#include <hardware/regs/addressmap.h>
#include <hardware/sync.h>
#include <pico/time.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/* RP2350 Datasheet §12.12.7: TRNG register offsets from TRNG_BASE (0x400F0000). */
#define TRNG_REG_IMR           (0x100U)
#define TRNG_REG_ISR           (0x104U)
#define TRNG_REG_ICR           (0x108U)
#define TRNG_REG_CONFIG        (0x10CU)
#define TRNG_REG_VALID         (0x110U)
#define TRNG_REG_EHR_DATA0     (0x114U)
#define TRNG_REG_RND_SRC_EN    (0x12CU)
#define TRNG_REG_SAMPLE_CNT1   (0x130U)
#define TRNG_REG_DEBUG_CONTROL (0x138U)
#define TRNG_REG_SW_RESET      (0x140U)
#define TRNG_REG_BUSY          (0x1B8U)
#define TRNG_REG_RST_BITS_CNT  (0x1BCU)

#define TRNG_ISR_EHR_VALID    (1U << 0U)
#define TRNG_ISR_AUTOCORR_ERR (1U << 1U)
#define TRNG_ISR_CRNGT_ERR    (1U << 2U)
#define TRNG_ISR_VN_ERR       (1U << 3U)
#define TRNG_ISR_ERR_MASK                                                      \
    (TRNG_ISR_AUTOCORR_ERR | TRNG_ISR_CRNGT_ERR | TRNG_ISR_VN_ERR)
#define TRNG_ISR_ALL_MASK (TRNG_ISR_EHR_VALID | TRNG_ISR_ERR_MASK)

/** @brief RP2350 Datasheet §12.12.2: SAMPLE_CNT1 must be at least 17. */
#define TRNG_SAMPLE_CNT_DEFAULT (100U)
#define TRNG_EHR_WORDS          (6U)

/* ==== Internal Types ====================================================== */

typedef struct rp2350TrngBatch
{
    uint32_t words[TRNG_EHR_WORDS];
    uint8_t  pos;
    uint8_t  avail;
} rp2350TrngBatch_t;

/* ==== Static Variables ==================================================== */

static bool               s_bReady = false;
static embrHalRngHealth_t s_health;
#if EMBR_HAL_THREAD_SAFE
static embrHalLock_t     s_lock;
static volatile uint32_t s_lockReady = 0U;
#endif

/* ==== Forward Declarations ================================================ */

static uint32_t        s_regRead(uint32_t offset);
static void            s_regWrite(uint32_t offset, uint32_t value);
static uint32_t        s_nowMs(void);
static void            s_trngStart(void);
static embrHalStatus_t s_trngNextWord(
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
        const uint32_t irq = save_and_disable_interrupts();
        if (s_lockReady == 0U)
        {
            embrHalLockInit(&s_lock);
            embrHalAtomicStoreU32Rel(&s_lockReady, 1U);
        }
        restore_interrupts(irq);
    }
    if (!embrHalLockTake(&s_lock, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
#endif

    if (!s_bReady)
    {
        s_trngStart();
        s_bReady = true;
    }

    rp2350TrngBatch_t     batch  = {0};
    const embrHalStatus_t status = embrHalRngFillFromWords(
        pOut, len, timeoutMs, &s_health, s_trngNextWord, &batch, s_nowMs
    );
    if (status == EMBR_HAL_ERROR)
    {
        s_trngStart();
    }

    for (uint8_t i = 0U; i < TRNG_EHR_WORDS; ++i)
    {
        batch.words[i] = 0U;
    }

#if EMBR_HAL_THREAD_SAFE
    embrHalLockGive(&s_lock);
#endif
    return status;
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_regRead
(
    uint32_t offset
)
{
    return *(const volatile uint32_t *)(uintptr_t)(TRNG_BASE + offset);
}

static void
s_regWrite
(
    uint32_t offset,
    uint32_t value
)
{
    *(volatile uint32_t *)(uintptr_t)(TRNG_BASE + offset) = value;
}

static uint32_t
s_nowMs
(
    void
)
{
    return to_ms_since_boot(get_absolute_time());
}

/** @brief Soft-resets and starts the TRNG with all hardware health tests on. */
static void
s_trngStart
(
    void
)
{
    s_regWrite(TRNG_REG_RND_SRC_EN, 0U);
    s_regWrite(TRNG_REG_SW_RESET, 1U);
    s_regWrite(TRNG_REG_IMR, TRNG_ISR_ALL_MASK);
    s_regWrite(TRNG_REG_ICR, TRNG_ISR_ALL_MASK);
    s_regWrite(TRNG_REG_DEBUG_CONTROL, 0U); // Keep autocorr, CRNGT and VN on.
    s_regWrite(TRNG_REG_CONFIG, 0U);
    s_regWrite(TRNG_REG_SAMPLE_CNT1, TRNG_SAMPLE_CNT_DEFAULT);
    s_regWrite(TRNG_REG_RST_BITS_CNT, 1U);
    s_regWrite(TRNG_REG_RND_SRC_EN, 1U);
    embrHalRngHealthReset(&s_health);
}

static embrHalStatus_t
s_trngNextWord
(
    void     *pCtx,
    uint32_t *pWord,
    uint32_t  remainingMs
)
{
    rp2350TrngBatch_t *pBatch = (rp2350TrngBatch_t *)pCtx;
    if (pBatch->pos < pBatch->avail)
    {
        *pWord = pBatch->words[pBatch->pos++];
        return EMBR_HAL_OK;
    }

    const uint32_t startMs = s_nowMs();
    while (true)
    {
        const uint32_t isr = s_regRead(TRNG_REG_ISR);
        if ((isr & TRNG_ISR_ERR_MASK) != 0U)
        {
            s_trngStart();
            return EMBR_HAL_ERROR;
        }
        if ((isr & TRNG_ISR_EHR_VALID) != 0U &&
            (s_regRead(TRNG_REG_VALID) & 1U) != 0U)
        {
            // Reading EHR_DATA5 last clears TRNG_VALID and starts the next block.
            for (uint8_t i = 0U; i < TRNG_EHR_WORDS; ++i)
            {
                pBatch->words[i] =
                    s_regRead(TRNG_REG_EHR_DATA0 + ((uint32_t)i * 4U));
            }
            s_regWrite(TRNG_REG_ICR, TRNG_ISR_EHR_VALID);
            pBatch->avail = TRNG_EHR_WORDS;
            pBatch->pos   = 1U;
            *pWord        = pBatch->words[0];
            return EMBR_HAL_OK;
        }
        if (remainingMs != EMBR_HAL_WAIT_FOREVER &&
            (s_nowMs() - startMs) >= remainingMs)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}
