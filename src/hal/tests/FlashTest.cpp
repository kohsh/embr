/**
 * @file FlashTest.cpp
 * @brief Unit tests for `embr/hal/flash.h`: what an object lets through to the
 *        backend, on a flash with the STM32F411's uneven sectors.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/flash.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{

/* ==== Constants =========================================================== */

constexpr uint32_t kKilobyte = 1024U;
constexpr uint32_t kSize     = 512U * kKilobyte;
/** @brief Where the 128 KB sectors begin. */
constexpr uint32_t kLarge = 128U * kKilobyte;

/* ==== Internal Types ====================================================== */

/** @brief A flash in memory: erasing sets bits, programming only clears them. */
class FakeFlash
{
  public:
    FakeFlash() : bytes(kSize, 0U)
    {
    }

    bool create(
        embrHalFlashConfig_t cfg
    )
    {
        static const embrHalFlashOps_t kOps = {
            .getInfo     = &FakeFlash::getInfo,
            .getSector   = &FakeFlash::getSector,
            .read        = &FakeFlash::read,
            .program     = &FakeFlash::program,
            .eraseSector = &FakeFlash::eraseSector,
        };
        return embrHalFlashBind(&obj, &cfg, &kOps, this);
    }

    embrHalFlashObj_t     obj{};
    std::vector<uint8_t>  bytes;
    std::vector<uint32_t> erased;
    int                   programs = 0;
    /** @brief The backend's answer to the next erase from this offset on. */
    uint32_t brokenFrom = UINT32_MAX;

  private:
    static void getInfo(
        void               *pCtx,
        embrHalFlashInfo_t *pInfo
    )
    {
        (void)pCtx;
        *pInfo = {.sizeBytes = kSize, .programBytes = 4U};
    }

    static void getSector(
        void                 *pCtx,
        uint32_t              offset,
        embrHalFlashSector_t *pSector
    )
    {
        (void)pCtx;
        ASSERT_LT(offset, kSize)
            << "the backend was asked for what isn't there";
        uint32_t size = kLarge;
        if (offset < 64U * kKilobyte)
        {
            size = 16U * kKilobyte;
        }
        else if (offset < kLarge)
        {
            size = 64U * kKilobyte;
        }
        *pSector = {.offset = offset - (offset % size), .sizeBytes = size};
    }

    static embrHalStatus_t read(
        void    *pCtx,
        uint32_t offset,
        void    *pOut,
        uint32_t len
    )
    {
        std::memcpy(
            pOut, static_cast<FakeFlash *>(pCtx)->bytes.data() + offset, len
        );
        return EMBR_HAL_OK;
    }

    static embrHalStatus_t program(
        void       *pCtx,
        uint32_t    offset,
        const void *pData,
        uint32_t    len
    )
    {
        auto       *pSelf  = static_cast<FakeFlash *>(pCtx);
        const auto *pBytes = static_cast<const uint8_t *>(pData);
        for (uint32_t i = 0U; i < len; ++i)
        {
            pSelf->bytes[offset + i] &= pBytes[i];
        }
        pSelf->programs++;
        return EMBR_HAL_OK;
    }

    static embrHalStatus_t eraseSector(
        void                       *pCtx,
        const embrHalFlashSector_t *pSector
    )
    {
        auto *pSelf = static_cast<FakeFlash *>(pCtx);
        if (pSector->offset >= pSelf->brokenFrom)
        {
            return EMBR_HAL_ERROR;
        }
        std::memset(
            pSelf->bytes.data() + pSector->offset, 0xFF, pSector->sizeBytes
        );
        pSelf->erased.push_back(pSector->offset);
        return EMBR_HAL_OK;
    }
};

} // namespace

/* ==== Tests =============================================================== */

TEST(
    HalFlashTest,
    ARegionIsWholeSectorsInsideTheFlash
)
{
    FakeFlash flash;
    EXPECT_TRUE(flash.create({.start = 0U, .sizeBytes = 0U})) << "all of it";
    EXPECT_EQ(flash.obj.iface.sizeBytes, kSize);
    EXPECT_TRUE(flash.create({.start = 3U * kLarge, .sizeBytes = kLarge}));
    EXPECT_TRUE(flash.create({.start = 3U * kLarge, .sizeBytes = 0U}));
    EXPECT_EQ(flash.obj.iface.sizeBytes, kLarge) << "the rest";
    EXPECT_TRUE(flash.create({.start = 0U, .sizeBytes = 32U * kKilobyte}));

    EXPECT_FALSE(flash.create({.start = 4096U, .sizeBytes = 0U}))
        << "starts inside a sector";
    EXPECT_FALSE(flash.create({.start = 0U, .sizeBytes = 20U * kKilobyte}))
        << "ends inside a sector";
    EXPECT_FALSE(flash.create({.start = kSize, .sizeBytes = 0U}));
    EXPECT_FALSE(
        flash.create({.start = 3U * kLarge, .sizeBytes = 2U * kLarge})
    );
    EXPECT_FALSE(flash.create({.start = kLarge, .sizeBytes = 0xFFFE0000U}))
        << "the sum overflows";
}

TEST(
    HalFlashTest,
    OffsetsCountFromTheRegion
)
{
    FakeFlash flash;
    ASSERT_TRUE(flash.create({.start = 2U * kLarge, .sizeBytes = kLarge}));
    const embrHalFlash_t *pFlash = &flash.obj.iface;
    ASSERT_EQ(embrHalFlashErase(pFlash, 0U, kLarge), EMBR_HAL_OK);
    EXPECT_EQ(flash.erased, std::vector<uint32_t>{2U * kLarge});

    const std::array<uint8_t, 4> data{1U, 2U, 3U, 4U};
    ASSERT_EQ(embrHalFlashProgram(pFlash, 8U, data.data(), 4U), EMBR_HAL_OK);
    EXPECT_EQ(flash.bytes[(2U * kLarge) + 8U], 1U);
    std::array<uint8_t, 4> back{};
    EXPECT_EQ(embrHalFlashRead(pFlash, 8U, back.data(), 4U), EMBR_HAL_OK);
    EXPECT_EQ(back, data);

    embrHalFlashSector_t sector{};
    EXPECT_EQ(embrHalFlashGetSector(pFlash, 100U, &sector), EMBR_HAL_OK);
    EXPECT_EQ(sector.offset, 0U);
    EXPECT_EQ(sector.sizeBytes, kLarge);
}

TEST(
    HalFlashTest,
    NothingOutsideTheRegionIsTouched
)
{
    FakeFlash flash;
    ASSERT_TRUE(flash.create({.start = kLarge, .sizeBytes = kLarge}));
    const embrHalFlash_t      *pFlash = &flash.obj.iface;
    const std::vector<uint8_t> before = flash.bytes;
    std::array<uint8_t, 8>     data{};
    embrHalFlashSector_t       sector{};

    EXPECT_EQ(
        embrHalFlashProgram(pFlash, kLarge - 4U, data.data(), 8U),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalFlashProgram(pFlash, 0xFFFFFFFCU, data.data(), 8U),
        EMBR_HAL_INVALID
    ) << "the end overflows";
    EXPECT_EQ(
        embrHalFlashRead(pFlash, kLarge, data.data(), 1U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(embrHalFlashErase(pFlash, kLarge, kLarge), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalFlashErase(pFlash, 0U, 2U * kLarge), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalFlashGetSector(pFlash, kLarge, &sector), EMBR_HAL_INVALID);
    EXPECT_EQ(flash.programs, 0);
    EXPECT_TRUE(flash.erased.empty());
    EXPECT_EQ(flash.bytes, before);
}

TEST(
    HalFlashTest,
    ProgramsWholeUnitsOnly
)
{
    FakeFlash flash;
    ASSERT_TRUE(flash.create({.start = 0U, .sizeBytes = 0U}));
    const embrHalFlash_t        *pFlash = &flash.obj.iface;
    const std::array<uint8_t, 8> data{};
    EXPECT_EQ(
        embrHalFlashProgram(pFlash, 2U, data.data(), 4U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalFlashProgram(pFlash, 0U, data.data(), 6U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(embrHalFlashProgram(pFlash, 0U, nullptr, 4U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalFlashProgram(pFlash, 0U, data.data(), 0U), EMBR_HAL_OK);
    EXPECT_EQ(flash.programs, 0);
}

TEST(
    HalFlashTest,
    ErasesSectorsOfEverySize
)
{
    FakeFlash flash;
    ASSERT_TRUE(flash.create({.start = 0U, .sizeBytes = 0U}));
    const embrHalFlash_t *pFlash = &flash.obj.iface;
    EXPECT_EQ(
        embrHalFlashErase(pFlash, 48U * kKilobyte, 208U * kKilobyte),
        EMBR_HAL_OK
    );
    EXPECT_EQ(
        flash.erased,
        (std::vector<uint32_t>{48U * kKilobyte, 64U * kKilobyte, kLarge})
    );
    flash.erased.clear();
    EXPECT_EQ(
        embrHalFlashErase(pFlash, 48U * kKilobyte, 64U * kKilobyte),
        EMBR_HAL_INVALID
    ) << "ends inside the 64 KB sector";
    EXPECT_TRUE(flash.erased.empty()) << "nothing, not half of it";
    EXPECT_EQ(embrHalFlashErase(pFlash, 0U, 0U), EMBR_HAL_OK);
    EXPECT_TRUE(flash.erased.empty());
}

TEST(
    HalFlashTest,
    AFailedEraseStopsThere
)
{
    FakeFlash flash;
    ASSERT_TRUE(flash.create({.start = kLarge, .sizeBytes = 0U}));
    flash.brokenFrom = 2U * kLarge;
    EXPECT_EQ(
        embrHalFlashErase(&flash.obj.iface, 0U, 3U * kLarge), EMBR_HAL_ERROR
    );
    EXPECT_EQ(flash.erased, std::vector<uint32_t>{kLarge});
}

TEST(
    HalFlashTest,
    AnObjectThatWasNeverMadeDoesNothing
)
{
    const embrHalFlashObj_t obj{};
    uint8_t                 byte = 0U;
    EXPECT_EQ(embrHalFlashRead(&obj.iface, 0U, &byte, 1U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalFlashErase(&obj.iface, 0U, 0U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalFlashRead(nullptr, 0U, &byte, 1U), EMBR_HAL_INVALID);
}
