/**
 * @file FakeFlash.cpp
 * @brief Strict flash model with cut injection and strict-ECC checks.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/sim/FakeFlash.h>

#include <embr/boot/contract/slot_layout.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <utility>

namespace embr::boot::sim
{

namespace
{
const embrBootSector_t *
findSector
(
    const embrBootLayout_t &layout,
    uint32_t                index
)
{
    for (size_t i = 0; i < layout.sectorCount; ++i)
    {
        if (layout.pSectors[i].index == index)
        {
            return &layout.pSectors[i];
        }
    }
    return nullptr;
}

uint32_t
readU32Le
(
    const uint8_t *pBytes
)
{
    return static_cast<uint32_t>(pBytes[0]) |
           (static_cast<uint32_t>(pBytes[1]) << 8U) |
           (static_cast<uint32_t>(pBytes[2]) << 16U) |
           (static_cast<uint32_t>(pBytes[3]) << 24U);
}
} // namespace

FakeFlash::FakeFlash
(
    const embrBootLayout_t &layout,
    uint32_t                seed
)
: m_layout(layout), m_base(layout.pSectors[0].address), m_rng(seed)
{
    const embrBootSector_t &last  = layout.pSectors[layout.sectorCount - 1];
    const size_t            words = (last.address + last.size - m_base) / 4U;
    // Copied from ready-made ones: filling them word by word is most of a
    // fuzzer's time in a build with sanitizers.
    static std::map<
        size_t, std::pair<std::vector<uint32_t>, std::vector<uint32_t>>>
          blanks;
    auto &blank = blanks[words];
    if (blank.first.empty())
    {
        blank.first.assign(words, 0xFFFFFFFFU);
        blank.second.assign(words, 0U);
    }
    m_words = blank.first;
    m_weak  = blank.second;
}

size_t
FakeFlash::indexOf
(
    uint32_t address
) const
{
    if (address < m_base || (address - m_base) / 4U >= m_words.size())
    {
        throw std::out_of_range("flash address out of range");
    }
    return (address - m_base) / 4U;
}

void
FakeFlash::read
(
    uint32_t address,
    uint8_t *pOut,
    size_t   len
)
{
    for (size_t i = 0; i < len; ++i)
    {
        const uint32_t a     = address + static_cast<uint32_t>(i);
        const size_t   w     = indexOf(a & ~3U);
        uint32_t       value = m_words[w];
        if (m_weak[w] != 0U)
        {
            value = (value & ~m_weak[w]) |
                    (static_cast<uint32_t>(m_rng()) & m_weak[w]);
        }
        pOut[i] = static_cast<uint8_t>(value >> (8U * (a & 3U)));
    }
}

uint32_t
FakeFlash::peekWord
(
    uint32_t address
) const
{
    return m_words[indexOf(address)];
}

bool
FakeFlash::cutNow()
{
    if (m_bDead)
    {
        return true;
    }
    const bool bCut = m_cutAt && *m_cutAt == m_ops;
    ++m_ops;
    return bCut;
}

/**
 * @brief The unit a program at @p address of @p len bytes goes in: the
 *        granule, or a state word's own length; 0 when bl_hal.h allows neither.
 */
uint16_t
FakeFlash::programUnit
(
    uint32_t address,
    size_t   len
) const
{
    const uint16_t granule = (m_layout.programGranuleBytes != 0U)
                                 ? m_layout.programGranuleBytes
                                 : 4U;
    if (len == 0U)
    {
        return 0U;
    }
    if ((address % granule) == 0U && (len % granule) == 0U)
    {
        return granule;
    }
    const uint16_t stride =
        (m_layout.stateWordStride != 0U) ? m_layout.stateWordStride : 4U;
    const uint16_t wordLen = embrBootSlotStateProgramBytes(granule, stride);
    const uint32_t end =
        m_layout.stateAddress +
        embrBootSlotStateOffset(EMBR_BOOT_STATE_IDX_COUNT, stride);
    if (address >= m_layout.stateAddress && address < end &&
        ((address - m_layout.stateAddress) % stride) == 0U && len == wordLen)
    {
        return wordLen;
    }
    return 0U;
}

bool
FakeFlash::programChunk
(
    uint32_t       chunkAddr,
    const uint8_t *pChunk,
    uint16_t       granule,
    bool           bCut
)
{
    if (m_layout.bStrictEcc)
    {
        for (size_t i = 0U; i < granule; i += 4U)
        {
            const size_t w = indexOf(chunkAddr + static_cast<uint32_t>(i));
            if (m_words[w] != 0xFFFFFFFFU || m_weak[w] != 0U)
            {
                ++m_violations;
                return false;
            }
        }
    }

    for (size_t i = 0U; i < granule; i += 4U)
    {
        const size_t   w       = indexOf(chunkAddr + static_cast<uint32_t>(i));
        const uint32_t value   = readU32Le(pChunk + i);
        const uint32_t toClear = ~value;
        if (!m_layout.bStrictEcc)
        {
            const uint32_t firm = m_words[w] & ~m_weak[w];
            // A firmly cleared bit asked to be 1.
            if (((~firm) & value & ~m_weak[w]) != 0U)
            {
                ++m_violations;
            }
        }
        if (bCut)
        {
            // Programming only adds charge: a bit that was firmly 0 before stays so.
            const uint32_t firmZero  = ~m_words[w] & ~m_weak[w];
            const uint32_t done      = toClear & static_cast<uint32_t>(m_rng());
            m_words[w]              &= ~done;
            if (!m_layout.bStrictEcc || done != 0U)
            {
                m_weak[w] |= toClear & ~done & m_words[w];
            }
            if (!m_layout.bStrictEcc)
            {
                m_weak[w] |= done & ~firmZero & static_cast<uint32_t>(m_rng());
            }
        }
        else
        {
            m_words[w] &= value;
            m_weak[w]  &= ~toClear; // Programming a bit to 0 makes it firm.
        }
    }
    return true;
}

bool
FakeFlash::program
(
    uint32_t       address,
    const uint8_t *pData,
    size_t         len
)
{
    const uint16_t granule = programUnit(address, len);
    if (pData == nullptr || granule == 0U)
    {
        return false;
    }
    // Validate range before mutating state.
    (void)indexOf(address);
    (void)indexOf(address + static_cast<uint32_t>(len) - 4U);

    if (m_bDead)
    {
        return true; // The CPU has no power: nothing happens.
    }
    const auto fault = faultNow();
    const bool bCut  = cutNow();
    if (fault.has_value())
    {
        // One bit stays 1 that should be 0, if there is any.
        const uint32_t value = readU32Le(pData);
        const size_t   w     = indexOf(address);
        if (fault == Fault::Lies && value != 0xFFFFFFFFU)
        {
            const uint32_t left  = ~value & (value + 1U);
            m_words[w]          &= value | left;
            return true;
        }
        return false;
    }

    for (size_t chunkOff = 0U; chunkOff < len; chunkOff += granule)
    {
        if (!programChunk(
                address + static_cast<uint32_t>(chunkOff), pData + chunkOff,
                granule, bCut
            ))
        {
            return false;
        }
    }

    if (bCut)
    {
        m_bDead = true;
    }
    return true;
}

/** @brief Before cutNow(), which counts the operation. */
std::optional<FakeFlash::Fault>
FakeFlash::faultNow()
{
    if (m_bDead || m_faultAt != m_ops)
    {
        return std::nullopt;
    }
    m_faultAt.reset();
    return m_fault;
}

bool
FakeFlash::eraseStart
(
    uint32_t eraseUnitIndex
)
{
    const embrBootSector_t *pSector = findSector(m_layout, eraseUnitIndex);
    if (pSector == nullptr || m_eraseSector)
    {
        return false;
    }
    if (m_bDead)
    {
        return true;
    }
    const size_t first = indexOf(pSector->address);
    const size_t count = pSector->size / 4U;
    const auto   fault = faultNow();
    if (fault == Fault::Refuses)
    {
        ++m_ops;
        return false;
    }
    m_bEraseFails       = fault == Fault::Fails;
    const uint32_t kept = m_words[first + (count / 2U)];
    if (cutNow())
    {
        for (size_t i = first; i < first + count; ++i)
        {
            const auto erased  = static_cast<uint32_t>(m_rng());
            m_words[i]        |= erased;
            m_weak[i] =
                static_cast<uint32_t>(m_rng()) & static_cast<uint32_t>(m_rng());
        }
        m_bDead = true;
        return true;
    }
    for (size_t i = first; i < first + count; ++i)
    {
        m_words[i] = 0xFFFFFFFFU;
        m_weak[i]  = 0U;
    }
    if (fault.has_value())
    {
        // A word in the middle is as before, or isn't blank at least.
        m_words[first + (count / 2U)] =
            kept == 0xFFFFFFFFU ? 0xFFFFFFFEU : kept;
    }
    m_eraseSector = eraseUnitIndex;
    // About 4 polls per 16 KB (at least 1 poll for 4 KB / 2 KB sectors).
    m_erasePollsLeft =
        static_cast<int>(std::max<uint32_t>(1U, pSector->size / 4096U));
    return true;
}

embrBootEraseState_t
FakeFlash::erasePoll()
{
    if (m_bDead)
    {
        return EMBR_BOOT_ERASE_BUSY;
    }
    if (!m_eraseSector)
    {
        return EMBR_BOOT_ERASE_DONE;
    }
    if (--m_erasePollsLeft > 0)
    {
        return EMBR_BOOT_ERASE_BUSY;
    }
    m_eraseSector.reset();
    return m_bEraseFails ? EMBR_BOOT_ERASE_ERROR : EMBR_BOOT_ERASE_DONE;
}

void
FakeFlash::powerOn()
{
    m_bDead = false;
    m_cutAt.reset();
    m_eraseSector.reset();
}

size_t
FakeFlash::weakWords() const
{
    size_t n = 0;
    for (uint32_t const weak : m_weak)
    {
        n += weak != 0U ? 1U : 0U;
    }
    return n;
}

void
FakeFlash::poke
(
    uint32_t                    address,
    const std::vector<uint8_t> &bytes
)
{
    for (size_t i = 0; i < bytes.size(); ++i)
    {
        const uint32_t a      = address + static_cast<uint32_t>(i);
        const size_t   w      = indexOf(a & ~3U);
        const uint32_t shift  = 8U * (a & 3U);
        m_words[w]            = (m_words[w] & ~(0xFFU << shift)) |
                                (static_cast<uint32_t>(bytes[i]) << shift);
        m_weak[w]            &= ~(0xFFU << shift);
    }
}

} // namespace embr::boot::sim
