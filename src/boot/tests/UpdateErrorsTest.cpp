/**
 * @file UpdateErrorsTest.cpp
 * @brief What `Updater` and `BootloaderClient` make of a bootloader that
 *        refuses, stalls, or answers something unexpected.
 */

/* ==== Application Includes ================================================ */
#include "sim/SimHelpers.h"

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace embr::boot::test;
using fu::UpdateError;
using namespace std::chrono_literals;

namespace
{

constexpr uint32_t kV2 = 0x02000000;

using Payload = std::vector<uint8_t>;

/**
 * @brief The simulated device, with some of its answers replaced: @p answer
 *        gets each request and returns the answer's payload, or nothing to
 *        let the device answer.
 */
class ReplacedAnswers : public SimTransport
{
  public:
    using Answer =
        std::function<std::optional<Payload>(const embrBootFrame_t &)>;

    ReplacedAnswers(
        SimDevice &device,
        Answer     answer
    )
    : SimTransport(device), m_device(device), m_answer(std::move(answer))
    {
    }

    void write(
        std::span<const uint8_t> data
    ) override
    {
        m_bAnswered = false;
        embrBootDecoder_t decoder;
        embrBootDecoderInit(&decoder);
        embrBootDecoderFeed(
            &decoder, data.data(), data.size(),
            [](const embrBootFrame_t *pFrame, void *pUserData)
            { static_cast<ReplacedAnswers *>(pUserData)->onRequest(*pFrame); },
            this
        );
        if (!m_bAnswered)
        {
            SimTransport::write(data);
        }
    }

  private:
    void onRequest(
        const embrBootFrame_t &request
    )
    {
        const auto payload = m_answer(request);
        if (!payload)
        {
            return;
        }
        m_bAnswered = true;
        uint8_t frame[EMBR_BOOT_MAX_ENCODED_FRAME];
        size_t  len = 0U;
        ASSERT_TRUE(embrBootFrameEncode(
            static_cast<uint8_t>(request.type | EMBR_BOOT_RESPONSE_BIT),
            request.seq, payload->data(),
            static_cast<uint16_t>(payload->size()), frame, sizeof frame, &len
        ));
        m_device.toHost().insert(m_device.toHost().end(), frame, frame + len);
    }

    SimDevice &m_device;
    Answer     m_answer;
    bool       m_bAnswered = false;
};

/** @brief `STATUS`'s answer: @p state, and @p lastError. */
Payload
statusAnswer
(
    embrBootState_t  state,
    embrBootStatus_t lastError = EMBR_BOOT_OK
)
{
    Payload payload(EMBR_BOOT_STATUS_RESPONSE_SIZE, 0U);
    payload[1]  = static_cast<uint8_t>(state);
    payload[11] = static_cast<uint8_t>(lastError);
    return payload;
}

/** @brief Answers every request of type @p command with @p payload. */
ReplacedAnswers::Answer
always
(
    uint8_t command,
    Payload payload
)
{
    return [command, payload = std::move(payload)](
               const embrBootFrame_t &request
           ) -> std::optional<Payload>
    {
        return request.type == command ? std::optional(payload) : std::nullopt;
    };
}

/** @brief Updates a blank device whose answers go through @p answer. */
fu::UpdateResult
updateWith
(
    ReplacedAnswers::Answer answer,
    fu::UpdaterOptions      options = {}
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    ReplacedAnswers      transport(device, std::move(answer));
    fu::BootloaderClient client(transport);
    return fu::Updater(client, options).run(makePackage(AppKind::Good, kV2));
}

/** @brief A device that has the whole image already, in an upload still open. */
void
leaveUploadOpen
(
    SimDevice         &device,
    const fu::Package &package
)
{
    device.powerOn();
    fu::UpdaterOptions stay;
    stay.bReboot = false;
    ASSERT_TRUE(runUpdate(device, package, stay).ok());
}

} // namespace

TEST(
    UpdateErrors,
    WhatIsNotAProtocol1BootloaderIsLeftAlone
)
{
    auto const result =
        updateWith(always(EMBR_BOOT_CMD_GET_INFO, {EMBR_BOOT_ERR_UNSUPPORTED}));
    EXPECT_EQ(result.error, UpdateError::NotABootloader);
    EXPECT_EQ(result.deviceStatus, EMBR_BOOT_ERR_UNSUPPORTED);

    Payload info(1U + EMBR_BOOT_INFO_PREFIX_SIZE, 0U);
    info[1U + EMBR_BOOT_INFO_PREFIX_LENGTH]  = EMBR_BOOT_INFO_PREFIX_SIZE;
    info[1U + EMBR_BOOT_INFO_PROTOCOL_MAJOR] = EMBR_BOOT_PROTOCOL_MAJOR + 1U;
    EXPECT_EQ(
        updateWith(always(EMBR_BOOT_CMD_GET_INFO, info)).error,
        UpdateError::NotABootloader
    );
}

TEST(
    UpdateErrors,
    TheHostRefusesAPackageForAnotherAddressOrANewerBootloader
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    const auto build = [](uint32_t loadAddress, uint16_t minProtocolMinor)
    {
        fu::PackageInfo info;
        info.boardId          = EMBR_REF_BOARD_ID;
        info.loadAddress      = loadAddress;
        info.minProtocolMinor = minProtocolMinor;
        return fu::PackageBuilder::build(
            makeAppBody(1024, AppKind::Good), info, testKey()
        );
    };
    auto result = runUpdate(device, build(EMBR_REF_APP_LOAD_ADDRESS + 4U, 0U));
    EXPECT_EQ(result.error, UpdateError::WrongLoadAddress);
    EXPECT_EQ(result.deviceStatus, EMBR_BOOT_OK) << "the device wasn't asked";
    result = runUpdate(device, build(EMBR_REF_APP_LOAD_ADDRESS, 99U));
    EXPECT_EQ(result.error, UpdateError::NeedsNewerBootloader);
    EXPECT_EQ(result.deviceStatus, EMBR_BOOT_OK) << "the device wasn't asked";
    EXPECT_EQ(device.flash().ops(), 0U);
}

TEST(
    UpdateErrors,
    ADeviceThatDoesNotAnswerIsATransportError
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    SimTransport transport(device);
    transport.dropWrites(1000);
    fu::BootloaderClient client(transport);
    const auto           result =
        fu::Updater(client).run(makePackage(AppKind::Good, kV2));
    EXPECT_EQ(result.error, UpdateError::Transport);
    EXPECT_FALSE(result.message.empty());
}

TEST(
    UpdateErrors,
    AnUnexpectedAnswerIsAProtocolError
)
{
    for (const Payload &answer :
         {Payload{}, Payload{0xFF}, Payload{EMBR_BOOT_OK, 1U, 2U}})
    {
        const auto result = updateWith(always(EMBR_BOOT_CMD_STATUS, answer));
        EXPECT_EQ(result.error, UpdateError::Protocol) << result.message;
        EXPECT_FALSE(result.message.empty());
    }
    const auto refused =
        updateWith(always(EMBR_BOOT_CMD_STATUS, {EMBR_BOOT_ERR_BAD_STATE}));
    EXPECT_EQ(refused.error, UpdateError::Protocol);
    EXPECT_EQ(refused.deviceStatus, EMBR_BOOT_ERR_BAD_STATE);
}

TEST(
    UpdateErrors,
    SaysWhyTheDeviceStoppedBeforeWriting
)
{
    const auto stoppedWith = [](embrBootStatus_t lastError)
    {
        const auto result = updateWith(always(
            EMBR_BOOT_CMD_STATUS, statusAnswer(EMBR_BOOT_STATE_IDLE, lastError)
        ));
        EXPECT_EQ(result.deviceStatus, lastError);
        return result.error;
    };
    EXPECT_EQ(stoppedWith(EMBR_BOOT_ERR_FLASH), UpdateError::EraseFailed);
    EXPECT_EQ(
        stoppedWith(EMBR_BOOT_ERR_CONSENT_DENIED), UpdateError::ConsentDenied
    );
    EXPECT_EQ(stoppedWith(EMBR_BOOT_ERR_BAD_FRAME), UpdateError::Protocol);
}

TEST(
    UpdateErrors,
    AnEraseThatNeverEndsFails
)
{
    fu::UpdaterOptions impatient;
    impatient.consentTimeout = 500ms;
    impatient.eraseTimeout   = 500ms;
    const auto erasing =
        always(EMBR_BOOT_CMD_STATUS, statusAnswer(EMBR_BOOT_STATE_ERASING));
    const auto result = updateWith(erasing, impatient);
    EXPECT_EQ(result.error, UpdateError::EraseFailed);
    EXPECT_EQ(result.message, "the erase took too long");

    // An earlier run's erase, which ABORT should have ended.
    SimDevice device(deviceOptions());
    device.powerOn();
    const auto package = makePackage(AppKind::Good, kV2);
    {
        SimTransport         transport(device);
        fu::BootloaderClient client(transport);
        ASSERT_TRUE(client.begin(package.headerBytes(), 0U).ok());
    }
    ASSERT_EQ(device.session().state, EMBR_BOOT_STATE_ERASING);
    ReplacedAnswers      transport(device, erasing);
    fu::BootloaderClient client(transport);
    const auto           earlier = fu::Updater(client, impatient).run(package);
    EXPECT_EQ(earlier.error, UpdateError::EraseFailed);
    EXPECT_EQ(earlier.message, "the previous erase took too long");
}

TEST(
    UpdateErrors,
    AFreshUploadThatFailsIsNotRepeated
)
{
    const auto countBegins = [](uint8_t command, Payload answer)
    {
        int        begins = 0;
        const auto result = updateWith(
            [&begins, command,
             &answer](const embrBootFrame_t &request) -> std::optional<Payload>
            {
                begins += request.type == EMBR_BOOT_CMD_BEGIN ? 1 : 0;
                return request.type == command ? std::optional(answer)
                                               : std::nullopt;
            }
        );
        EXPECT_EQ(begins, 1);
        return std::pair(result.error, result.deviceStatus);
    };
    EXPECT_EQ(
        countBegins(EMBR_BOOT_CMD_WRITE, {EMBR_BOOT_ERR_NOT_ERASED}),
        std::pair(UpdateError::WriteFailed, EMBR_BOOT_ERR_NOT_ERASED)
    );
    // Fewer bytes accepted than sent.
    EXPECT_EQ(
        countBegins(EMBR_BOOT_CMD_WRITE, {EMBR_BOOT_OK, 4U, 0U, 0U, 0U}),
        std::pair(UpdateError::WriteFailed, EMBR_BOOT_ERR_FLASH)
    );
    EXPECT_EQ(
        countBegins(EMBR_BOOT_CMD_FINISH, {EMBR_BOOT_ERR_HASH_MISMATCH}),
        std::pair(UpdateError::VerifyFailed, EMBR_BOOT_ERR_HASH_MISMATCH)
    );
}

TEST(
    UpdateErrors,
    AResumedUploadStartsAfreshOnlyIfAnEraseCanHelp
)
{
    const auto package = makePackage(AppKind::Good, kV2);
    for (const bool bErasable : {true, false})
    {
        SimDevice device(deviceOptions());
        leaveUploadOpen(device, package);
        int             writes = 0;
        ReplacedAnswers transport(
            device,
            [&](const embrBootFrame_t &request) -> std::optional<Payload>
            {
                if ((request.type != EMBR_BOOT_CMD_WRITE) || (writes++ > 0))
                {
                    return std::nullopt;
                }
                return Payload{
                    static_cast<uint8_t>(
                        bErasable ? EMBR_BOOT_ERR_NOT_ERASED
                                  : EMBR_BOOT_ERR_OUT_OF_RANGE
                    ),
                };
            }
        );
        fu::BootloaderClient client(transport);
        const auto           result = fu::Updater(client).run(package);
        EXPECT_EQ(result.ok(), bErasable) << result.message;
        EXPECT_FALSE(bErasable && result.bResumed);
    }
}

TEST(
    UpdateErrors,
    APollIntervalOfZeroStillUpdates
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    fu::UpdaterOptions eager;
    eager.pollInterval = 0ms;
    const auto result =
        runUpdate(device, makePackage(AppKind::Good, kV2), eager);
    EXPECT_TRUE(result.ok()) << result.message;
}

TEST(
    UpdateErrors,
    EveryValueHasItsOwnName
)
{
    std::set<std::string> names;
    for (int i = 0; i <= static_cast<int>(UpdateError::Protocol); ++i)
    {
        const char *pName = fu::Updater::errorName(static_cast<UpdateError>(i));
        EXPECT_STRNE(pName, "unknown") << i;
        EXPECT_TRUE(names.insert(pName).second) << pName;
    }
    names.clear();
    for (const auto status : {
             EMBR_BOOT_OK,
             EMBR_BOOT_ERR_BAD_FRAME,
             EMBR_BOOT_ERR_UNSUPPORTED,
             EMBR_BOOT_ERR_BAD_STATE,
             EMBR_BOOT_ERR_BAD_HEADER,
             EMBR_BOOT_ERR_WRONG_BOARD,
             EMBR_BOOT_ERR_TOO_LARGE,
             EMBR_BOOT_ERR_NEEDS_NEWER_BOOTLOADER,
             EMBR_BOOT_ERR_BAD_SIGNATURE,
             EMBR_BOOT_ERR_CONSENT_DENIED,
             EMBR_BOOT_ERR_UNSAFE_POWER,
             EMBR_BOOT_ERR_OUT_OF_RANGE,
             EMBR_BOOT_ERR_NOT_ERASED,
             EMBR_BOOT_ERR_FLASH,
             EMBR_BOOT_ERR_HASH_MISMATCH,
         })
    {
        const char *pName = fu::Updater::statusName(status);
        EXPECT_STRNE(pName, "UNKNOWN") << status;
        EXPECT_TRUE(names.insert(pName).second) << pName;
    }

    EXPECT_STREQ(fu::Updater::stateName(EMBR_BOOT_STATE_IDLE), "idle");
    EXPECT_STREQ(fu::Updater::stateName(EMBR_BOOT_STATE_FINISHED), "finished");
    EXPECT_STREQ(fu::Updater::stateName(0xFF), "?");
    EXPECT_STREQ(
        fu::Updater::reasonName(EMBR_BOOT_REASON_FAILED_TRIALS), "failed-trials"
    );
    EXPECT_STREQ(fu::Updater::reasonName(0xFF), "?");
    EXPECT_STREQ(
        fu::Updater::appStatusName(EMBR_BOOT_APP_UNCONFIRMED), "unconfirmed"
    );
    EXPECT_STREQ(fu::Updater::appStatusName(0xFF), "?");
}

TEST(
    BootloaderClientErrors,
    AnInfoThatIsTooShortIsABadResponse
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    ReplacedAnswers transport(
        device, always(EMBR_BOOT_CMD_GET_INFO, {EMBR_BOOT_OK, 1U, 2U})
    );
    fu::BootloaderClient client(transport);
    EXPECT_THROW((void)client.getInfo(), fu::BadResponse);
}

TEST(
    BootloaderClientErrors,
    OptionalInfoThatIsTooShortIsLeftOut
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    Payload info(1U + EMBR_BOOT_INFO_PREFIX_SIZE, 0U);
    info[1U + EMBR_BOOT_INFO_PREFIX_LENGTH] = EMBR_BOOT_INFO_PREFIX_SIZE;
    const auto append = [&info](uint8_t type, const Payload &value)
    {
        info.push_back(type);
        info.push_back(static_cast<uint8_t>(value.size()));
        info.insert(info.end(), value.begin(), value.end());
    };
    append(EMBR_BOOT_TLV_CRASH, {7U, 1U});
    append(EMBR_BOOT_TLV_RESET_FLAGS, {1U, 2U, 3U});
    append(EMBR_BOOT_TLV_SLOT_HEADER_LO, Payload(128U, 1U));
    append(EMBR_BOOT_TLV_KEY_IDS, {4U, 5U});

    ReplacedAnswers transport(device, always(EMBR_BOOT_CMD_GET_INFO, info));
    fu::BootloaderClient client(transport);
    const auto           reply = client.getInfo();
    ASSERT_TRUE(reply.ok());
    EXPECT_EQ(reply.value.crashCount, 0U);
    EXPECT_EQ(reply.value.resetCause, 0U);
    EXPECT_TRUE(reply.value.slotHeader.empty()) << "only half of it came";
    EXPECT_EQ(reply.value.keyIds, (Payload{4U, 5U})) << "the rest still counts";
}
