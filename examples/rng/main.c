/**
 * @file main.c
 * @brief Exercises the hardware RNG: verifies bytes are neither constant nor
 *        repeating, checks argument validation, and verifies health-error
 *        reporting and recovery.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/rng.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define SAMPLE_BYTES (32U)
#define CHUNK_BYTES  (16U)
#define EXTRA_CHUNKS (8U)
#define TIMEOUT_MS   (500U)

/* ==== Forward Declarations ================================================ */

static bool s_isConstant(const uint8_t *pBuf, size_t len);
static bool s_isZeroed(const uint8_t *pBuf, size_t len);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("rng");

    uint8_t bufA[SAMPLE_BYTES] = {0U};
    uint8_t bufB[SAMPLE_BYTES] = {0U};

    // Argument validation.
    embrExampleRequire(
        embrHalRngFill(NULL, SAMPLE_BYTES, TIMEOUT_MS) == EMBR_HAL_INVALID,
        "accepted null output"
    );
    embrExampleRequire(
        embrHalRngFill(bufA, 0U, TIMEOUT_MS) == EMBR_HAL_OK,
        "zero length failed"
    );

    // Two distinct 32-byte samples: neither constant nor repeating.
    embrExampleRequire(
        embrHalRngFill(bufA, sizeof bufA, TIMEOUT_MS) == EMBR_HAL_OK,
        "first fill failed"
    );
    embrExampleRequire(!s_isConstant(bufA, sizeof bufA), "first fill constant");

    embrExampleRequire(
        embrHalRngFill(bufB, sizeof bufB, TIMEOUT_MS) == EMBR_HAL_OK,
        "second fill failed"
    );
    embrExampleRequire(
        !s_isConstant(bufB, sizeof bufB), "second fill constant"
    );
    embrExampleRequire(
        memcmp(bufA, bufB, sizeof bufA) != 0, "samples repeated"
    );

    // Odd-sized fill (not a multiple of 4 bytes).
    uint8_t odd[13] = {0U};
    embrExampleRequire(
        embrHalRngFill(odd, sizeof odd, TIMEOUT_MS) == EMBR_HAL_OK,
        "odd fill failed"
    );
    embrExampleRequire(!s_isConstant(odd, sizeof odd), "odd fill constant");

    // Continue drawing chunks; in Renode, twin.py injects a hardware health
    // fault partway through to verify EMBR_HAL_ERROR reporting and recovery.
    uint8_t prev[CHUNK_BYTES];
    memcpy(prev, bufB, CHUNK_BYTES);
    uint32_t errorsSeen = 0U;

    for (uint32_t i = 0U; i < EXTRA_CHUNKS; ++i)
    {
        uint8_t               chunk[CHUNK_BYTES];
        const embrHalStatus_t st =
            embrHalRngFill(chunk, sizeof chunk, TIMEOUT_MS);
        if (st == EMBR_HAL_ERROR)
        {
            embrExampleRequire(
                s_isZeroed(chunk, sizeof chunk),
                "buffer not wiped on health error"
            );
            embrExamplePrint("rng health error reported");
            errorsSeen++;

            // Immediate retry after backend recovery must succeed.
            embrExampleRequire(
                embrHalRngFill(chunk, sizeof chunk, TIMEOUT_MS) == EMBR_HAL_OK,
                "rng did not recover after health error"
            );
            embrExampleRequire(
                !s_isConstant(chunk, sizeof chunk), "recovered chunk constant"
            );
            embrExampleRequire(
                memcmp(chunk, prev, sizeof chunk) != 0,
                "recovered chunk repeated"
            );
            embrExamplePrint("rng recovered");
        }
        else
        {
            embrExampleRequire(st == EMBR_HAL_OK, "unexpected rng failure");
            embrExampleRequire(
                !s_isConstant(chunk, sizeof chunk), "chunk constant"
            );
            embrExampleRequire(
                memcmp(chunk, prev, sizeof chunk) != 0, "chunk repeated"
            );
        }
        memcpy(prev, chunk, sizeof chunk);
    }

    embrExamplePrintValue("health errors recovered", errorsSeen);
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isConstant
(
    const uint8_t *pBuf,
    size_t         len
)
{
    for (size_t i = 1U; i < len; ++i)
    {
        if (pBuf[i] != pBuf[0])
        {
            return false;
        }
    }
    return true;
}

static bool
s_isZeroed
(
    const uint8_t *pBuf,
    size_t         len
)
{
    for (size_t i = 0U; i < len; ++i)
    {
        if (pBuf[i] != 0U)
        {
            return false;
        }
    }
    return true;
}
