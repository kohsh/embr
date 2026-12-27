/**
 * @file retained.c
 * @brief `embr/hal/retained.h` on every chip: a length and a checksum before the data.
 */

/* ==== Application Includes ================================================ */
#include "retained.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/retained.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define WORD       ((uint32_t)sizeof(uint32_t))
#define AT_HEAD    0U /**< #MARK and the length. */
#define AT_SUM     1U /**< The checksum of that and the data. */
#define HEAD_WORDS 2U
#define MARK       0x45520000U /**< "ER": all ones or zeros are no block. */
#define SUM_START  0x811C9DC5U
#define SUM_FACTOR 0x01000193U

/* ==== Forward Declarations ================================================ */

static uint32_t s_sum(uint32_t head, uint32_t words);

/* ==== Function Implementations ============================================ */

size_t
embrHalRetainedSize
(
    void
)
{
    return ((size_t)embrHalChipRetainedPort.count - HEAD_WORDS) * WORD;
}

bool
embrHalRetainedSave
(
    const void *pData,
    size_t      bytes
)
{
    const embrHalRetainedPort_t *pPort = &embrHalChipRetainedPort;
    if (pData == NULL || bytes == 0U || bytes > embrHalRetainedSize())
    {
        return false;
    }
    // From here on there is no block, until its head is back.
    pPort->write(AT_HEAD, 0U);
    const uint32_t words = ((uint32_t)bytes + WORD - 1U) / WORD;
    for (uint32_t i = 0U; i < words; ++i)
    {
        const size_t done = (size_t)i * WORD;
        const size_t left = bytes - done;
        uint32_t     word = 0U;
        (void)memcpy(
            &word, (const uint8_t *)pData + done, left < WORD ? left : WORD
        );
        pPort->write(HEAD_WORDS + i, word);
    }
    const uint32_t head = MARK | (uint32_t)bytes;
    pPort->write(AT_SUM, s_sum(head, words));
    pPort->write(AT_HEAD, head);
    return true;
}

bool
embrHalRetainedLoad
(
    void  *pData,
    size_t bytes
)
{
    const embrHalRetainedPort_t *pPort = &embrHalChipRetainedPort;
    if (pData == NULL || bytes == 0U || bytes > embrHalRetainedSize())
    {
        return false;
    }
    const uint32_t head  = MARK | (uint32_t)bytes;
    const uint32_t words = ((uint32_t)bytes + WORD - 1U) / WORD;
    if (pPort->read(AT_HEAD) != head ||
        pPort->read(AT_SUM) != s_sum(head, words))
    {
        return false;
    }
    for (uint32_t i = 0U; i < words; ++i)
    {
        const size_t   done = (size_t)i * WORD;
        const size_t   left = bytes - done;
        const uint32_t word = pPort->read(HEAD_WORDS + i);
        (void)memcpy((uint8_t *)pData + done, &word, left < WORD ? left : WORD);
    }
    return true;
}

/* ==== Static Function Implementations ===================================== */

/** @brief FNV-1a by words, stirred: each bit of them changes it. */
static uint32_t
s_sum
(
    uint32_t head,
    uint32_t words
)
{
    uint32_t sum = (SUM_START ^ head) * SUM_FACTOR;
    for (uint32_t i = 0U; i < words; ++i)
    {
        sum = (sum ^ embrHalChipRetainedPort.read(HEAD_WORDS + i)) * SUM_FACTOR;
        sum ^= sum >> 15U;
    }
    return sum;
}
