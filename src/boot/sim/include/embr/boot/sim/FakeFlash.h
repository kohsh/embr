/**
 * @file FakeFlash.h
 * @brief A strict model of internal/QSPI flash for bootloader tests.
 *
 * - Programming only clears bits; asking a firmly-cleared bit to be 1 is
 *   counted as a violation (the real part would leave it 0).
 * - When @c layout.bStrictEcc is true (STM32G4), any write to a non-erased
 *   or weak granule counts as a violation and returns false.
 * - Erases take several polls, like the real part's busy flag.
 * - Every program and erase is an operation; a power cut can be armed at any
 *   operation. The cut operation is left half done: a program clears a
 *   random subset of its bits and leaves them weak, but for those that were
 *   programmed before, which only get more charge; an erase leaves the
 *   sector a mix of old, erased and weak bits. Weak bits read randomly until
 *   programmed again or erased. After the cut the flash is dead: nothing
 *   more changes until powerOn().
 * - A program is whole granules at a granule-aligned address, or one state
 *   word's embrBootSlotStateProgramBytes() at its own address (bl_hal.h);
 *   anything else is refused.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/core/bl_layout.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <vector>

namespace embr::boot::sim
{

/** @addtogroup embr_boot_sim
 * @{
 */

/**
 * @brief Flash with operation counting, cut injection and weak bits.
 * @since boot_sim 1.0.0
 */
class FakeFlash
{
  public:
    /** @brief Erased flash shaped like @p layout. */
    FakeFlash(const embrBootLayout_t &layout, uint32_t seed);

    void read(uint32_t address, uint8_t *pOut, size_t len);
    bool program(uint32_t address, const uint8_t *pData, size_t len);
    bool eraseStart(uint32_t eraseUnitIndex);
    embrBootEraseState_t erasePoll();

    /** @brief Cuts the power during operation number @p op (counted from 0). */
    void armCut(
        uint64_t op
    )
    {
        m_cutAt = op;
    }

    /** @brief What a worn or badly supplied flash does, once. */
    enum class Fault : uint8_t
    {
        Refuses, /**< The operation says that it failed, and has done nothing. */
        Lies, /**< It says that it worked, but one word isn't as it should be. */
        Fails, /**< An erase starts, and says at the end that it failed. */
    };

    /** @brief Operation number @p op (counted from 0) goes wrong like @p fault. */
    void armFault(
        uint64_t op,
        Fault    fault
    )
    {
        m_faultAt = op;
        m_fault   = fault;
    }

    /** @brief The power is back: the flash works again, no cut armed. */
    void powerOn();

    /** @brief True after the armed cut happened. */
    [[nodiscard]] bool dead() const
    {
        return m_bDead;
    }

    /** @brief Program and erase operations so far. */
    [[nodiscard]] uint64_t ops() const
    {
        return m_ops;
    }

    /** @brief Programs that violated flash rules (bit 0->1 or strict-ECC overwrite). */
    [[nodiscard]] int violations() const
    {
        return m_violations;
    }

    /** @brief Words currently holding weak bits. */
    [[nodiscard]] size_t weakWords() const;

    /** @brief Writes bytes directly (test setup, no rules). */
    void poke(uint32_t address, const std::vector<uint8_t> &bytes);

    /** @brief Reads one word without weak-bit noise (the stored value). */
    [[nodiscard]] uint32_t peekWord(uint32_t address) const;
    /** @brief The whole flash's words, from the first sector's address. */
    [[nodiscard]] const std::vector<uint32_t> &words() const
    {
        return m_words;
    }

  private:
    [[nodiscard]] size_t   indexOf(uint32_t address) const;
    bool                   cutNow();
    std::optional<Fault>   faultNow();
    [[nodiscard]] uint16_t programUnit(uint32_t address, size_t len) const;
    bool                   programChunk(
        uint32_t       chunkAddr,
        const uint8_t *pChunk,
        uint16_t       granule,
        bool           bCut
    );

    const embrBootLayout_t &m_layout;
    uint32_t                m_base;
    std::vector<uint32_t>   m_words;
    std::vector<uint32_t>   m_weak;
    std::mt19937            m_rng;
    uint64_t                m_ops = 0;
    std::optional<uint64_t> m_cutAt;
    std::optional<uint64_t> m_faultAt;
    Fault                   m_fault       = Fault::Refuses;
    bool                    m_bEraseFails = false;
    bool                    m_bDead       = false;
    int                     m_violations  = 0;
    std::optional<uint32_t> m_eraseSector;
    int                     m_erasePollsLeft = 0;
};

/** @} */

} // namespace embr::boot::sim
