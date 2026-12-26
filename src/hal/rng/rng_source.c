/**
 * @file rng_source.c
 * @brief Random bytes from a chip's random words, and nothing if they aren't random.
 */

/* ==== Application Includes ================================================ */
#include "rng_source.h"

/* ==== Forward Declarations ================================================ */

static embrHalStatus_t
s_nextWord(embrHalRngSource_t *pSource, uint32_t *pWord, uint32_t withinMs);

/* ==== Function Implementations ============================================ */

embrHalStatus_t
embrHalRngSourceFill
(
    embrHalRngSource_t *pSource,
    uint8_t            *pOut,
    size_t              len,
    uint32_t            timeoutMs
)
{
    const embrHalRngPort_t *pPort   = pSource->pPort;
    const uint32_t          startMs = pPort->nowMs();
    embrHalStatus_t         status  = EMBR_HAL_OK;
    if (!pSource->bStarted)
    {
        status            = pPort->start();
        pSource->bStarted = status == EMBR_HAL_OK;
        pSource->bHasLast = false;
    }

    size_t filled = 0U;
    while (status == EMBR_HAL_OK && filled < len)
    {
        const uint32_t gone = pPort->nowMs() - startMs;
        uint32_t       word = 0U;
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER && gone > timeoutMs)
        {
            status = EMBR_HAL_TIMEOUT;
            break;
        }
        status = s_nextWord(
            pSource, &word,
            timeoutMs == EMBR_HAL_WAIT_FOREVER ? timeoutMs : timeoutMs - gone
        );
        for (uint32_t i = 0U; i < 4U && filled < len; ++i)
        {
            pOut[filled] = (uint8_t)(word >> (8U * i));
            ++filled;
        }
    }

    if (status != EMBR_HAL_OK)
    {
        // All of it, not only what was written: nobody is to take it for random.
        for (size_t i = 0U; i < len; ++i)
        {
            pOut[i] = 0U;
        }
    }
    if (pSource->bStarted && pPort->end != NULL)
    {
        pPort->end();
    }
    if (status == EMBR_HAL_ERROR || pPort->bStartEachTime)
    {
        pSource->bStarted = false;
    }
    return status;
}

/* ==== Static Function Implementations ===================================== */

static embrHalStatus_t
s_nextWord
(
    embrHalRngSource_t *pSource,
    uint32_t           *pWord,
    uint32_t            withinMs
)
{
    uint32_t              word   = 0U;
    const embrHalStatus_t status = pSource->pPort->word(&word, withinMs);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    const bool bStuck = pSource->bHasLast && word == pSource->last;
    pSource->bHasLast = true;
    pSource->last     = word;
    if (bStuck)
    {
        return EMBR_HAL_ERROR;
    }
    *pWord = word;
    return EMBR_HAL_OK;
}
