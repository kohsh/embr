/**
 * @file SessionTest.cpp
 * @brief M-*: the update session, spoken to message by message: what no well-behaved host
 *        sends, and what a flash or a board can do in between.
 */

/* ==== Application Includes ================================================ */
#include "sim/SimHelpers.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/core/bl_slot.h>
#include <embr/boot/image/image_header.h>
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/protocol/bl_protocol.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <gtest/gtest.h>
#include <vector>

using namespace embr::boot::test;

namespace
{

using Bytes = std::vector<uint8_t>;

constexpr uint32_t kFlash = 0x08000000U;

template <size_t N>
constexpr std::array<embrBootSector_t, N>
sectorsOf
(
    uint32_t size
)
{
    std::array<embrBootSector_t, N> sectors{};
    for (uint32_t i = 0U; i < N; ++i)
    {
        sectors[i] = {.index = i, .address = kFlash + (i * size), .size = size};
    }
    return sectors;
}

constexpr auto kSectors = sectorsOf<64>(4096U);

/** @brief A slot from sector 17 on; its state words are in sector 16 or inline. */
embrBootLayout_t
layoutOf
(
    uint16_t granule,
    bool     bStrict,
    bool     bStateSector
)
{
    const uint32_t slot = kFlash + (17U * 4096U);
    return {
        .pSectors            = kSectors.data(),
        .sectorCount         = static_cast<uint32_t>(kSectors.size()),
        .slotFirstSector     = 17U,
        .slotAddress         = slot,
        .slotSize            = 47U * 4096U,
        .stateAddress        = bStateSector ? kFlash + (16U * 4096U)
                                            : slot + EMBR_BOOT_SLOT_OFF_STATE,
        .stateSectorIndex    = bStateSector ? 16U : UINT32_MAX,
        .programGranuleBytes = granule,
        .stateWordStride     = granule,
        .bStrictEcc          = bStrict,
        .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
        .ramStart            = EMBR_REF_RAM_START,
        .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
    };
}

/** @brief A host that says exactly what it is told to. */
class Host
{
  public:
    explicit Host(
        SimDevice &device
    )
    : m_device(device)
    {
        embrBootDecoderInit(&m_decoder);
    }

    /** @brief The answer's payload, its status first; empty: none came. Until the next one. */
    const Bytes &ask(
        uint8_t      type,
        const Bytes &payload = {}
    )
    {
        const Bytes frame = encode(type, payload);
        m_device.toHost().clear();
        m_device.hostWrite(frame.data(), frame.size());
        listen();
        return m_answer;
    }

    static Bytes encode(
        uint8_t      type,
        const Bytes &payload
    )
    {
        Bytes  out(2048U);
        size_t length = 0U;
        EXPECT_TRUE(embrBootFrameEncode(
            type, 7U, payload.data(), static_cast<uint16_t>(payload.size()),
            out.data(), out.size(), &length
        ));
        out.resize(length);
        return out;
    }

    /** @brief Takes in what the device has sent. */
    void listen()
    {
        m_answer.clear();
        const Bytes got(m_device.toHost().begin(), m_device.toHost().end());
        m_device.toHost().clear();
        embrBootDecoderFeed(
            &m_decoder, got.data(), got.size(),
            [](const embrBootFrame_t *pFrame, void *pUser)
            {
                static_cast<Host *>(pUser)->m_answer.assign(
                    pFrame->pPayload, pFrame->pPayload + pFrame->payloadLen
                );
            },
            this
        );
    }

    uint8_t status(
        uint8_t      type,
        const Bytes &payload = {}
    )
    {
        (void)ask(type, payload);
        return m_answer.empty() ? 0xFFU : m_answer.front();
    }

    uint8_t begin(
        const Bytes &package,
        uint8_t      flags = 0U
    )
    {
        Bytes payload(EMBR_BOOT_BEGIN_REQUEST_SIZE, flags);
        std::copy_n(
            package.begin(), EMBR_BOOT_IMAGE_HEADER_SIZE, payload.begin()
        );
        return status(EMBR_BOOT_CMD_BEGIN, payload);
    }

    uint8_t write(
        uint32_t     offset,
        const Bytes &data
    )
    {
        Bytes payload(EMBR_BOOT_WRITE_HEADER_SIZE + data.size());
        embrBootImageWriteU32(payload.data(), offset);
        std::ranges::copy(data, payload.begin() + EMBR_BOOT_WRITE_HEADER_SIZE);
        return status(EMBR_BOOT_CMD_WRITE, payload);
    }

    /** @brief From @p from to @p to of the body, in pieces of @p piece. */
    uint8_t writeBody(
        const Bytes &package,
        uint32_t     from,
        uint32_t     to,
        uint32_t     piece = 512U
    )
    {
        for (uint32_t at = from; at < to; at += piece)
        {
            const auto first =
                package.begin() + EMBR_BOOT_IMAGE_HEADER_SIZE + at;
            const uint8_t got =
                write(at, Bytes(first, first + std::min(piece, to - at)));
            if (got != EMBR_BOOT_OK)
            {
                return got;
            }
        }
        return EMBR_BOOT_OK;
    }

    /** @brief Runs until the erase is over: receiving, or idle after a failure. */
    embrBootState_t settle()
    {
        for (int i = 0; i < 60000 && state() == EMBR_BOOT_STATE_ERASING; ++i)
        {
            m_device.run(1U);
        }
        return state();
    }

    [[nodiscard]] embrBootState_t state() const
    {
        return m_device.session().state;
    }

  private:
    SimDevice        &m_device;
    embrBootDecoder_t m_decoder{};
    Bytes             m_answer;
};

uint32_t
bodySize
(
    const Bytes &package
)
{
    return static_cast<uint32_t>(package.size() - EMBR_BOOT_IMAGE_HEADER_SIZE);
}

/** @brief An unsigned package, whose header a test may change and seal again. */
Bytes
unsignedPackage()
{
    return makePackage(AppKind::Good, 1U, std::nullopt).bytes();
}

} // namespace

TEST(
    BootSession,
    M01_MessagesThatAreTooShortOrOutOfPlace
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    Host        host(device);
    const Bytes package = makePackage(AppKind::Good, 1U).bytes();

    EXPECT_EQ(
        host.status(EMBR_BOOT_CMD_BEGIN, Bytes(100U)), EMBR_BOOT_ERR_BAD_FRAME
    );
    EXPECT_EQ(host.status(EMBR_BOOT_CMD_REBOOT), EMBR_BOOT_ERR_BAD_FRAME);
    EXPECT_TRUE(host.ask(EMBR_BOOT_CMD_STATUS | EMBR_BOOT_RESPONSE_BIT).empty())
        << "an answer isn't a question";

    ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
    EXPECT_EQ(host.begin(package), EMBR_BOOT_ERR_BAD_STATE) << "it erases";
    EXPECT_EQ(
        host.status(EMBR_BOOT_CMD_REBOOT, {EMBR_BOOT_REBOOT_APP}),
        EMBR_BOOT_ERR_BAD_STATE
    );
    ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);

    const uint32_t size = bodySize(package);
    EXPECT_EQ(
        host.status(EMBR_BOOT_CMD_WRITE, {1U, 2U}), EMBR_BOOT_ERR_BAD_FRAME
    );
    EXPECT_EQ(host.write(0U, {}), EMBR_BOOT_ERR_OUT_OF_RANGE);
    EXPECT_EQ(host.write(0U, Bytes(6U)), EMBR_BOOT_ERR_OUT_OF_RANGE);
    EXPECT_EQ(host.write(2U, Bytes(4U)), EMBR_BOOT_ERR_OUT_OF_RANGE);
    EXPECT_EQ(host.write(size + 4U, Bytes(4U)), EMBR_BOOT_ERR_OUT_OF_RANGE);
    EXPECT_EQ(host.write(size - 4U, Bytes(8U)), EMBR_BOOT_ERR_OUT_OF_RANGE);

    // Whatever follows a REBOOT is not heard any more.
    Bytes both = Host::encode(EMBR_BOOT_CMD_REBOOT, {EMBR_BOOT_REBOOT_STAY});
    const Bytes after = Host::encode(EMBR_BOOT_CMD_ABORT, {});
    both.insert(both.end(), after.begin(), after.end());
    device.toHost().clear();
    device.hostWrite(both.data(), both.size());
    EXPECT_EQ(host.state(), EMBR_BOOT_STATE_RECEIVING);
}

TEST(
    BootSession,
    M02_AnAbortEndsTheEraseAtEveryStep
)
{
    const embrBootLayout_t plain  = layoutOf(256U, false, true);
    const embrBootLayout_t strict = layoutOf(8U, true, true);
    for (const embrBootLayout_t *pLayout : {&plain, &strict})
    {
        const Bytes package =
            makePackage(AppKind::Good, 1U, testKey(), 6000U, 0U, 0U, pLayout)
                .bytes();
        int  finished = 0;
        bool bOpen    = false;
        for (uint32_t ms = 0U; finished == 0 && ms < 60000U; ++ms)
        {
            SimDevice device(deviceOptions(1U, pLayout));
            device.powerOn();
            Host host(device);
            ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
            device.run(ms);
            if (host.state() == EMBR_BOOT_STATE_RECEIVING)
            {
                ++finished;
                break;
            }
            ASSERT_EQ(host.status(EMBR_BOOT_CMD_ABORT), EMBR_BOOT_OK);
            ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_IDLE)
                << "after " << ms << " ms";
            EXPECT_EQ(device.session().lastError, EMBR_BOOT_OK);
            bOpen =
                bOpen || device.session().uploadStatus == EMBR_BOOT_UPLOAD_OPEN;
            // And the next one goes through.
            if (ms % 50U == 0U)
            {
                ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
                ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);
            }
        }
        EXPECT_EQ(finished, 1);
        EXPECT_TRUE(bOpen) << "none came as late as the last step";
    }
}

TEST(
    BootSession,
    M03_NothingIsWrittenWhileTheSupplyMayBeTooLow
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    Host        host(device);
    const Bytes package = makePackage(AppKind::Good, 1U).bytes();
    const auto  safe    = device.hal().optionBytes;
    const auto  unsafe  = +[](void *) -> uint32_t
    {
        return EMBR_BOOT_OPT_BOR_MASK << EMBR_BOOT_OPT_BOR_SHIFT;
    };
    const auto portable = +[](void *) -> uint32_t
    {
        return EMBR_BOOT_OPT_PORTABLE_BOR;
    };

    device.hal().optionBytes = unsafe;
    EXPECT_EQ(host.begin(package), EMBR_BOOT_ERR_UNSAFE_POWER);
    device.hal().optionBytes = portable;
    ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
    ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);
    const uint64_t ops       = device.flash().ops();
    device.hal().optionBytes = unsafe;
    EXPECT_EQ(host.writeBody(package, 0U, 512U), EMBR_BOOT_ERR_UNSAFE_POWER);
    EXPECT_EQ(host.status(EMBR_BOOT_CMD_FINISH), EMBR_BOOT_ERR_UNSAFE_POWER);
    EXPECT_EQ(device.flash().ops(), ops);
    device.config().bRequireBor = false;
    EXPECT_EQ(host.writeBody(package, 0U, bodySize(package)), EMBR_BOOT_OK);
    device.hal().optionBytes = safe;
    EXPECT_EQ(host.status(EMBR_BOOT_CMD_FINISH), EMBR_BOOT_OK);
}

TEST(
    BootSession,
    M04_FinishBelievesOnlyWhatIsInFlash
)
{
    const embrBootLayout_t strict = layoutOf(8U, true, false);
    enum class Harm : uint8_t
    {
        Header,
        Consent,
        FirstLine,
        Hash,
    };
    for (const Harm harm :
         {Harm::Header, Harm::Consent, Harm::FirstLine, Harm::Hash})
    {
        const embrBootLayout_t *pLayout =
            harm == Harm::FirstLine ? &strict : nullptr;
        auto options                = deviceOptions(1U, pLayout);
        options.consentPressAfterMs = 10U;
        SimDevice device(options);
        device.powerOn();
        Host  host(device);
        Bytes package =
            makePackage(AppKind::Good, 1U, std::nullopt, 2048U, 0U, 0U, pLayout)
                .bytes();
        if (harm == Harm::Hash)
        {
            // Its CRC is right and its hash isn't.
            package[EMBR_BOOT_IMAGE_OFF_BODY_HASH] ^= 1U;
            embrBootImageHeaderSeal(package.data());
        }
        ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
        ASSERT_EQ(host.state(), EMBR_BOOT_STATE_CONSENT);
        device.run(500U);
        ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);
        ASSERT_EQ(host.writeBody(package, 0U, bodySize(package)), EMBR_BOOT_OK);

        const uint32_t slot   = device.config().pLayout->slotAddress;
        uint8_t        wanted = EMBR_BOOT_ERR_FLASH;
        switch (harm)
        {
            case Harm::Header:
                device.flash().poke(
                    slot + EMBR_BOOT_IMAGE_OFF_VERSION, {0x00U}
                );
                break;
            case Harm::Consent:
                device.flash().poke(
                    embrBootSlotStateAddress(
                        &device.config(), EMBR_BOOT_STATE_IDX_CONSENTED
                    ),
                    {0x00U}
                );
                wanted = EMBR_BOOT_ERR_CONSENT_DENIED;
                break;
            case Harm::FirstLine: device.flash().poke(slot, {0x00U}); break;
            case Harm::Hash: wanted = EMBR_BOOT_ERR_HASH_MISMATCH; break;
        }
        EXPECT_EQ(host.status(EMBR_BOOT_CMD_FINISH), wanted)
            << "harm " << static_cast<int>(harm);
        device.reset(EMBR_BOOT_RESET_PIN);
        EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader)
            << "harm " << static_cast<int>(harm);
    }
}

/** Pages of 256 bytes are put together from smaller writes, which may come in any order. */
TEST(
    BootSession,
    M05_WritesThatDontFillAPage
)
{
    const embrBootLayout_t layout = layoutOf(256U, false, true);
    SimDevice              device(deviceOptions(1U, &layout));
    device.powerOn();
    Host        host(device);
    const Bytes package =
        makePackage(AppKind::Good, 1U, testKey(), 2048U, 0U, 0U, &layout)
            .bytes();
    ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
    ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);

    const uint32_t size = bodySize(package);
    ASSERT_EQ(host.writeBody(package, 0U, 100U, 20U), EMBR_BOOT_OK);
    ASSERT_EQ(host.writeBody(package, 40U, 60U, 20U), EMBR_BOOT_OK)
        << "a part again";
    // Another page before this one is full: it is written as it is, with the rest erased.
    ASSERT_EQ(host.writeBody(package, 512U, size), EMBR_BOOT_OK);
    // Back to the middle of the first page: what is there is kept.
    ASSERT_EQ(host.writeBody(package, 100U, 512U, 52U), EMBR_BOOT_OK);
    EXPECT_EQ(host.status(EMBR_BOOT_CMD_FINISH), EMBR_BOOT_OK);
    device.reset(EMBR_BOOT_RESET_PIN);
    EXPECT_EQ(device.mode(), SimDevice::Mode::App);
}

TEST(
    BootSession,
    M06_WhatIsWrittenStaysWritten
)
{
    const embrBootLayout_t pages  = layoutOf(256U, false, true);
    const embrBootLayout_t strict = layoutOf(8U, true, false);
    for (const embrBootLayout_t *pLayout : {&pages, &strict})
    {
        SimDevice device(deviceOptions(1U, pLayout));
        device.powerOn();
        Host        host(device);
        const Bytes package =
            makePackage(AppKind::Good, 1U, testKey(), 2048U, 0U, 0U, pLayout)
                .bytes();
        ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
        ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);
        EXPECT_EQ(host.write(0U, Bytes(256U, 0xFFU)), EMBR_BOOT_OK)
            << "as good as nothing";
        EXPECT_EQ(host.write(0U, Bytes(256U, 0x0FU)), EMBR_BOOT_OK);
        EXPECT_EQ(host.write(0U, Bytes(256U, 0x0FU)), EMBR_BOOT_OK)
            << "the same again";
        EXPECT_EQ(host.write(0U, Bytes(256U, 0xF0U)), EMBR_BOOT_ERR_NOT_ERASED);
        if (pLayout->bStrictEcc)
        {
            EXPECT_EQ(
                host.write(0U, Bytes(256U, 0x01U)), EMBR_BOOT_ERR_NOT_ERASED
            ) << "no line twice, not even to clear more bits";
        }
        EXPECT_EQ(device.flash().violations(), 0);
        // A page that is only begun says so when the next one comes, or at the end.
        if (pLayout == &pages)
        {
            ASSERT_EQ(host.write(0U, Bytes(4U, 0xF0U)), EMBR_BOOT_OK);
            EXPECT_EQ(host.write(1024U, Bytes(4U)), EMBR_BOOT_ERR_NOT_ERASED);
            ASSERT_EQ(host.write(0U, Bytes(4U, 0xF0U)), EMBR_BOOT_OK);
            EXPECT_EQ(
                host.status(EMBR_BOOT_CMD_FINISH), EMBR_BOOT_ERR_NOT_ERASED
            );
        }
    }
}

TEST(
    BootSession,
    M07_AskingForConsent
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    Host        host(device);
    const Bytes package = unsignedPackage();

    device.setButton(true); // Since before the question
    ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
    EXPECT_EQ(host.begin(package), EMBR_BOOT_ERR_BAD_STATE);
    device.run(500U);
    EXPECT_EQ(host.state(), EMBR_BOOT_STATE_CONSENT) << "that was no answer";
    device.setButton(false);
    device.run(10U);
    device.setButton(true);
    device.run(10U);
    ASSERT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);
    device.setButton(false);

    // The upload resumes without asking again, unless the flash has lost the answer.
    ASSERT_EQ(host.status(EMBR_BOOT_CMD_ABORT), EMBR_BOOT_OK);
    ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
    EXPECT_EQ(host.state(), EMBR_BOOT_STATE_RECEIVING);
    ASSERT_EQ(host.status(EMBR_BOOT_CMD_ABORT), EMBR_BOOT_OK);
    device.flash().poke(
        embrBootSlotStateAddress(
            &device.config(), EMBR_BOOT_STATE_IDX_CONSENTED
        ),
        {0x00U}
    );
    ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
    EXPECT_EQ(host.state(), EMBR_BOOT_STATE_CONSENT);
}

TEST(
    BootSession,
    M08_BackToTheAppAfterAWhile
)
{
    SimDevice device(deviceOptions());
    device.install(makePackage(AppKind::Good, 1U).bytes());
    device.powerOn();
    device.hal().display = nullptr; // Not every board has one
    device.resetWithButton();
    ASSERT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_BUTTON);
    device.run(device.config().idleTimeoutMs + 100U);
    EXPECT_EQ(device.mode(), SimDevice::Mode::App);
}

TEST(
    BootSession,
    M09_InfoCountsNoMoreCrashesThanFitIntoAByte
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    Host host(device);
    device.mailbox().crashCount = 1000U;
    const Bytes info            = host.ask(EMBR_BOOT_CMD_GET_INFO);
    ASSERT_GT(info.size(), 1U);
    uint8_t crashes = 0U;
    EXPECT_TRUE(embrBootInfoForEachTlv(
        &info[1], info.size() - 1U,
        [](uint8_t type, const uint8_t *pData, uint8_t, void *pUser)
        {
            if (type == EMBR_BOOT_TLV_CRASH)
            {
                *static_cast<uint8_t *>(pUser) = pData[0];
            }
        },
        &crashes
    ));
    EXPECT_EQ(crashes, 255U);
}

/** Every kind of flash that a layout can describe, also with its fields left at 0. */
TEST(
    BootSession,
    M10_AnUpdateOnEveryKindOfFlash
)
{
    const embrBootLayout_t zeros       = layoutOf(0U, false, false);
    const embrBootLayout_t strictState = layoutOf(8U, true, true);
    for (const embrBootLayout_t *pLayout : {&zeros, &strictState})
    {
        SimDevice device(deviceOptions(1U, pLayout));
        device.powerOn();
        const auto result = runUpdate(
            device,
            makePackage(AppKind::Good, 5U, testKey(), 6000U, 0U, 0U, pLayout)
        );
        EXPECT_TRUE(result.ok()) << result.message;
        device.run(1000U);
        EXPECT_EQ(device.mode(), SimDevice::Mode::App);
        EXPECT_EQ(device.appVersion(), 5U);
        EXPECT_EQ(device.flash().violations(), 0);
    }
}

/** The state words may be in a big sector, or in one that isn't in the layout's list. */
TEST(
    BootSession,
    M11_TheStateSectorIsCheckedWhateverItsSize
)
{
    constexpr uint32_t               kBig = 16384U;
    std::array<embrBootSector_t, 20> sectors{};
    sectors[0] = {
        .index   = 0U,
        .address = kFlash,
        .size    = kBig,
    };
    for (uint32_t i = 1U; i < sectors.size(); ++i)
    {
        sectors[i] = {
            .index   = i,
            .address = kFlash + kBig + ((i - 1U) * 4096U),
            .size    = 4096U,
        };
    }
    embrBootLayout_t listed   = layoutOf(256U, false, true);
    listed.pSectors           = sectors.data();
    listed.sectorCount        = static_cast<uint32_t>(sectors.size());
    listed.slotFirstSector    = 1U;
    listed.slotAddress        = kFlash + kBig;
    listed.slotSize           = 19U * 4096U;
    listed.stateAddress       = kFlash;
    listed.stateSectorIndex   = 0U;
    embrBootLayout_t unlisted = listed;
    unlisted.pSectors         = &sectors[1];
    unlisted.sectorCount      = 19U;
    unlisted.slotFirstSector  = 0U;
    embrBootLayout_t noStride = unlisted;
    noStride.stateWordStride  = 0U;

    const Bytes package =
        makePackage(AppKind::Good, 1U, testKey(), 2048U, 0U, 0U, &listed)
            .bytes();
    for (const embrBootLayout_t *pSeen : {&listed, &unlisted, &noStride})
    {
        SimDevice device(deviceOptions(1U, &listed));
        device.config().pLayout = pSeen;
        device.powerOn();
        Host host(device);
        ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
        if (pSeen == &noStride)
        {
            // Its words lie closer than pages are: the flash can't take them one by one.
            (void)host.settle();
            continue;
        }
        EXPECT_EQ(host.settle(), EMBR_BOOT_STATE_RECEIVING);
    }
}

/** For the bug where a state word that a cut has torn is written over in strict flash. */
TEST(
    BootSession,
    M12_ATornStateWordInStrictFlashIsLeftAlone
)
{
    const embrBootLayout_t layout = layoutOf(8U, true, false);
    SimDevice              device(deviceOptions(1U, &layout));
    device.powerOn();
    Host        host(device);
    const Bytes package =
        makePackage(AppKind::Good, 1U, testKey(), 2048U, 0U, 0U, &layout)
            .bytes();
    ASSERT_EQ(host.begin(package), EMBR_BOOT_OK);
    for (int i = 0;
         i < 60000 && device.session().eraseStep != EMBR_BOOT_STEP_MARK_OPEN;
         ++i)
    {
        device.run(1U);
    }
    ASSERT_EQ(device.session().eraseStep, EMBR_BOOT_STEP_MARK_OPEN);
    device.flash().poke(
        embrBootSlotStateAddress(
            &device.config(), EMBR_BOOT_STATE_IDX_UPLOAD_OPEN
        ),
        {0x12U}
    );
    EXPECT_EQ(host.settle(), EMBR_BOOT_STATE_IDLE);
    EXPECT_EQ(device.session().lastError, EMBR_BOOT_ERR_FLASH);
    EXPECT_EQ(device.flash().violations(), 0);
}

/** A configuration that says it has more keys than there is room for. */
TEST(
    BootSession,
    M13_NoKeyIsLookedForPastTheLastOne
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    device.config().keyCount = 0xFFU;
    for (uint8_t &id : device.config().keyIds)
    {
        id = 1U;
    }
    Host host(device);
    EXPECT_EQ(
        host.begin(
            makePackage(AppKind::Good, 1U, testKey(), 2048U, 0U, 9U).bytes()
        ),
        EMBR_BOOT_OK
    );
    EXPECT_EQ(host.state(), EMBR_BOOT_STATE_CONSENT)
        << "as for any key it doesn't know";
}
