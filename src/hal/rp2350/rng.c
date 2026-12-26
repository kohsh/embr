/**
 * @file rng.c
 * @brief RP2350 hardware TRNG HAL implementation (RP2350 Datasheet §12.12).
 */

/* ==== Application Includes ================================================ */
#include "../rng/rng_source.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>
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

static rp2350TrngBatch_t s_batch;

/* ==== Forward Declarations ================================================ */

static uint32_t        s_regRead(uint32_t offset);
static void            s_regWrite(uint32_t offset, uint32_t value);
static embrHalStatus_t s_start(void);
static embrHalStatus_t s_word(uint32_t *pWord, uint32_t withinMs);
static void            s_end(void);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalRngPort_t embrHalChipRngPort = {
    .start = s_start,
    .word  = s_word,
    .end   = s_end,
    .nowMs = embrHalSystemGetTickMs,
};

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

/** @brief Soft-resets and starts the TRNG with all hardware health tests on. */
static embrHalStatus_t
s_start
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
    s_batch = (rp2350TrngBatch_t){0};
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_word
(
    uint32_t *pWord,
    uint32_t  withinMs
)
{
    if (s_batch.pos < s_batch.avail)
    {
        *pWord = s_batch.words[s_batch.pos++];
        return EMBR_HAL_OK;
    }

    const uint32_t startMs = embrHalSystemGetTickMs();
    for (;;)
    {
        const uint32_t isr = s_regRead(TRNG_REG_ISR);
        if ((isr & TRNG_ISR_ERR_MASK) != 0U)
        {
            return EMBR_HAL_ERROR;
        }
        if ((isr & TRNG_ISR_EHR_VALID) != 0U &&
            (s_regRead(TRNG_REG_VALID) & 1U) != 0U)
        {
            // Reading EHR_DATA5, the last, starts the next block.
            for (uint32_t i = 0U; i < TRNG_EHR_WORDS; ++i)
            {
                s_batch.words[i] = s_regRead(TRNG_REG_EHR_DATA0 + (i * 4U));
            }
            s_regWrite(TRNG_REG_ICR, TRNG_ISR_EHR_VALID);
            s_batch.avail = TRNG_EHR_WORDS;
            s_batch.pos   = 1U;
            *pWord        = s_batch.words[0];
            return EMBR_HAL_OK;
        }
        if (withinMs != EMBR_HAL_WAIT_FOREVER &&
            (embrHalSystemGetTickMs() - startMs) > withinMs)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}

/** @brief Forgets the words that nobody took. */
static void
s_end
(
    void
)
{
    s_batch = (rp2350TrngBatch_t){0};
}
