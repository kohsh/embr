/**
 * @file rng_source.h
 * @brief embrHalRngFill() on whatever makes random words: the same on every chip.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/rng.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* ==== Type Definitions ==================================================== */

/** @brief The chip's generator. */
typedef struct embrHalRngPort
{
    /** Turns it on, also again after an error. */
    embrHalStatus_t (*start)(void);
    /** The next word, waiting up to @p withinMs; #EMBR_HAL_ERROR if it isn't random. */
    embrHalStatus_t (*word)(uint32_t *pWord, uint32_t withinMs);
    /** After each call of embrHalRngFill(). NULL if there is nothing to do. */
    void (*end)(void);
    /** Started for each call, because end() turns it off. */
    bool bStartEachTime;
    uint32_t (*nowMs)(void);
} embrHalRngPort_t;

/** @brief One generator, and the last word it made. */
typedef struct embrHalRngSource
{
    const embrHalRngPort_t *pPort;
    bool                    bStarted;
    bool                    bHasLast;
    uint32_t                last;
} embrHalRngSource_t;

/* ==== Constants =========================================================== */

/** @brief What the backend provides. */
extern const embrHalRngPort_t embrHalChipRngPort;

/* ==== Function Prototypes ================================================= */

/**
 * @brief Fills @p pOut from @p pSource, or wipes all of it. A word that is the same as
 *        the one before counts as an error (FIPS 140-2, 4.9.2): the generator is stuck.
 */
embrHalStatus_t embrHalRngSourceFill(
    embrHalRngSource_t *pSource,
    uint8_t            *pOut,
    size_t              len,
    uint32_t            timeoutMs
);
