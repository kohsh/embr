/**
 * @file BootFuzzCommon.h
 * @brief Independent oracles, flash layouts, and protocol helpers for Embr Boot
 *        fuzz harnesses.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "BootFrameOracle.h"

#include "../tests/TestKeys.h"
#include "../tests/sim/FakeFlash.h"
#include "../tests/sim/SimDevice.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/core/bl_layout.h>
#include <embr/boot/image/image_header.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/reference/blackpill/board.h>
#include <fuzzer/FuzzedDataProvider.h>
#include <monocypher.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace embr::boot::fuzz
{

/** @brief The flash at one moment, to check what must not change after it. */
struct FlashSnapshot
{
    std::vector<uint32_t> words;
    uint64_t              ops = 0U; /**< The flash's operation count then. */
};

/** @brief Independent CRC-32/MPEG-2 over 32-bit LE words. */
inline uint32_t
oracleCrc32(
    const uint8_t *pData,
    size_t         len
)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0U; (i + 4U) <= len; i += 4U)
    {
        crc ^= oracleReadU32(&pData[i]);
        for (int bit = 0; bit < 32; ++bit)
        {
            if ((crc & 0x80000000UL) != 0U)
            {
                crc = (crc << 1U) ^ 0x04C11DB7UL;
            }
            else
            {
                crc <<= 1U;
            }
        }
    }
    return crc;
}

/** @brief STM32G4 strict-ECC layout (2 KB pages, 8-byte granule). */
inline const embrBootLayout_t *
strictEccLayout()
{
    static const auto kSectors = []
    {
        std::array<embrBootSector_t, 256U> sectors{};
        for (uint32_t i = 0U; i < 256U; ++i)
        {
            sectors[i] = {
                .index   = i,
                .address = 0x08000000U + (i * 2048U),
                .size    = 2048U,
            };
        }
        return sectors;
    }();
    static const embrBootLayout_t kLayout = {
        .pSectors            = kSectors.data(),
        .sectorCount         = static_cast<uint32_t>(kSectors.size()),
        .slotFirstSector     = 24U,
        .slotAddress         = 0x0800C000UL,
        .slotSize            = 232UL * 2048UL,
        .stateAddress        = 0x0800C000UL + EMBR_BOOT_SLOT_OFF_STATE,
        .stateSectorIndex    = UINT32_MAX,
        .programGranuleBytes = 8U,
        .stateWordStride     = 8U,
        .bStrictEcc          = true,
        .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
        .ramStart            = EMBR_REF_RAM_START,
        .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
    };
    return &kLayout;
}

/** @brief RP2350 flash: 4 KB sectors, 256-byte pages, and the state words in a
 *         sector of their own, a page each. */
inline const embrBootLayout_t *
pagedLayout()
{
    static const auto kSectors = []
    {
        std::array<embrBootSector_t, 128U> sectors{};
        for (uint32_t i = 0U; i < sectors.size(); ++i)
        {
            sectors[i] = {
                .index   = i,
                .address = 0x10000000U + (i * 4096U),
                .size    = 4096U,
            };
        }
        return sectors;
    }();
    static const embrBootLayout_t kLayout = {
        .pSectors            = kSectors.data(),
        .sectorCount         = static_cast<uint32_t>(kSectors.size()),
        .slotFirstSector     = 17U,
        .slotAddress         = 0x10011000UL,
        .slotSize            = 111UL * 4096UL,
        .stateAddress        = 0x10010000UL,
        .stateSectorIndex    = 16U,
        .programGranuleBytes = 256U,
        .stateWordStride     = 256U,
        .bStrictEcc          = false,
        .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
        .ramStart            = EMBR_REF_RAM_START,
        .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
    };
    return &kLayout;
}

/** @brief ESP32 flash: as pagedLayout(), but the state words 4 bytes apart. */
inline const embrBootLayout_t *
pagedNarrowStateLayout()
{
    static const embrBootLayout_t kLayout = []
    {
        embrBootLayout_t layout = *pagedLayout();
        layout.stateWordStride  = 4U;
        return layout;
    }();
    return &kLayout;
}

/** @brief One of the four kinds of flash the supported boards have. */
inline const embrBootLayout_t *
pickLayout(
    FuzzedDataProvider &fdp
)
{
    const embrBootLayout_t *const layouts[] = {
        embrRefBlackPillBoardLayout(),
        strictEccLayout(),
        pagedLayout(),
        pagedNarrowStateLayout(),
    };
    return fdp.PickValueInArray(layouts);
}

inline const embr::boot::test::TestKey &
cachedTestKey()
{
    static const embr::boot::test::TestKey kKey(0x11U);
    return kKey;
}

inline bool
oracleCheckImageHeader(
    const uint8_t *pRaw,
    uint32_t       boardId,
    uint32_t       loadAddress,
    uint32_t       maxBodySize,
    uint16_t       protocolMinor,
    bool           bRequireMagic
)
{
    if (bRequireMagic && (oracleReadU32(&pRaw[EMBR_BOOT_IMAGE_OFF_MAGIC]) !=
                          EMBR_BOOT_IMAGE_MAGIC))
    {
        return false;
    }
    if (oracleReadU32(&pRaw[EMBR_BOOT_IMAGE_OFF_HEADER_CRC]) !=
        oracleCrc32(
            &pRaw[EMBR_BOOT_IMAGE_CRC_BEGIN],
            EMBR_BOOT_IMAGE_CRC_END - EMBR_BOOT_IMAGE_CRC_BEGIN
        ))
    {
        return false;
    }
    const uint16_t headerVer =
        oracleReadU16(&pRaw[EMBR_BOOT_IMAGE_OFF_HEADER_VERSION]);
    const uint16_t headerSize =
        oracleReadU16(&pRaw[EMBR_BOOT_IMAGE_OFF_HEADER_SIZE]);
    const uint32_t hdrBoardId =
        oracleReadU32(&pRaw[EMBR_BOOT_IMAGE_OFF_BOARD_ID]);
    const uint32_t hdrLoadAddr =
        oracleReadU32(&pRaw[EMBR_BOOT_IMAGE_OFF_LOAD_ADDRESS]);
    const uint32_t bodySize =
        oracleReadU32(&pRaw[EMBR_BOOT_IMAGE_OFF_BODY_SIZE]);
    const uint16_t minProto =
        oracleReadU16(&pRaw[EMBR_BOOT_IMAGE_OFF_MIN_PROTOCOL_MINOR]);
    const uint16_t sigScheme =
        oracleReadU16(&pRaw[EMBR_BOOT_IMAGE_OFF_SIGNATURE_SCHEME]);

    return (headerVer == EMBR_BOOT_IMAGE_HEADER_VERSION) &&
           (headerSize == EMBR_BOOT_IMAGE_HEADER_SIZE) &&
           (hdrBoardId == boardId) && (hdrLoadAddr == loadAddress) &&
           (bodySize > 0U) && (bodySize <= maxBodySize) &&
           ((bodySize % 4U) == 0U) && (minProto <= protocolMinor) &&
           ((sigScheme == EMBR_BOOT_IMAGE_SIG_NONE) ||
            (sigScheme == EMBR_BOOT_IMAGE_SIG_ED25519));
}

inline bool
oracleCheckImageBodyAndVectors(
    embr::boot::test::FakeFlash &flash,
    const embrBootLayout_t      &layout,
    const uint8_t               *pHeader,
    bool                         bCheckSha512
)
{
    const uint32_t bodySize =
        oracleReadU32(&pHeader[EMBR_BOOT_IMAGE_OFF_BODY_SIZE]);
    const uint32_t expectedCrc =
        oracleReadU32(&pHeader[EMBR_BOOT_IMAGE_OFF_BODY_CRC]);
    const uint32_t bodyAddr = layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
    if ((bodySize < 8U) ||
        (bodySize > (layout.slotSize - EMBR_BOOT_SLOT_OFF_BODY)) ||
        ((bodySize % 4U) != 0U))
    {
        return false;
    }

    std::vector<uint8_t> body(bodySize);
    flash.read(bodyAddr, body.data(), body.size());
    if (oracleCrc32(body.data(), body.size()) != expectedCrc)
    {
        return false;
    }
    if (bCheckSha512)
    {
        std::array<uint8_t, 64U> full{};
        crypto_sha512(full.data(), body.data(), body.size());
        if (std::memcmp(
                full.data(), &pHeader[EMBR_BOOT_IMAGE_OFF_BODY_HASH], 32U
            ) != 0)
        {
            return false;
        }
    }

    const uint32_t sp        = oracleReadU32(&body[0]);
    const uint32_t entry     = oracleReadU32(&body[4]);
    const uint32_t entryAddr = entry & ~1UL;
    return (sp > layout.ramStart) && (sp <= layout.mailboxAddress) &&
           ((sp & 7U) == 0U) && ((entry & 1U) != 0U) &&
           (entryAddr >= bodyAddr) && (entryAddr < (bodyAddr + bodySize));
}

inline FlashSnapshot
snapshotFlash(
    const embr::boot::test::FakeFlash &flash
)
{
    return {.words = flash.words(), .ops = flash.ops()};
}

/** @brief True if the @p len bytes at @p address are as they were at @p snap. */
inline bool
flashUnchanged(
    const embr::boot::test::FakeFlash &flash,
    const embrBootLayout_t            &layout,
    const FlashSnapshot               &snap,
    uint32_t                           address,
    uint32_t                           len
)
{
    const size_t first = (address - layout.pSectors[0].address) / 4U;
    return std::memcmp(&flash.words()[first], &snap.words[first], len) == 0;
}

/** @brief Aborts if anything outside the app slot has changed since @p snap.
 *         Quick when the flash has seen no operation since the last call. */
inline void
verifyProtectedFlashUnchanged(
    const embr::boot::test::FakeFlash &flash,
    const embrBootLayout_t            &layout,
    FlashSnapshot                     &snap
)
{
    if (flash.ops() == snap.ops)
    {
        return;
    }
    snap.ops               = flash.ops();
    const uint32_t slotEnd = layout.slotAddress + layout.slotSize;
    for (uint32_t i = 0U; i < layout.sectorCount; ++i)
    {
        const embrBootSector_t &s = layout.pSectors[i];
        const bool bInSlot        = (s.address < slotEnd) &&
                                    ((s.address + s.size) > layout.slotAddress);
        if (!bInSlot && (s.index != layout.stateSectorIndex) &&
            !flashUnchanged(flash, layout, snap, s.address, s.size))
        {
            std::abort();
        }
    }
}

} // namespace embr::boot::fuzz
