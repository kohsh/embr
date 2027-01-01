/**
 * @file ToolCommandsTest.cpp
 * @brief Unit tests for embr_boot_tool commands (keygen, pubkey, pack,
 *        inspect, info, update, reboot) and file/hex helpers.
 */

/* ==== Application Includes ================================================ */
#include "ToolCommands.h"
#include "RefBoard.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/boot/sim/SimDevice.h>
#include <embr/boot/update/PackageBuilder.h>
#include <embr/reference/blackpill/board.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace embr::boot::tool
{

namespace
{

using embr::boot::tool::test::refAppBody;
using embr::boot::tool::test::refBoardOptions;

std::filesystem::path
tempDir()
{
    const auto dir =
        std::filesystem::temp_directory_path() / "embr_boot_tool_commands_test";
    std::filesystem::create_directories(dir);
    return dir;
}

SigningKey
makeSeedKey
(
    uint8_t base
)
{
    std::array<uint8_t, 32> seed{};
    for (size_t i = 0; i < seed.size(); ++i)
    {
        seed[i] = static_cast<uint8_t>(base + i);
    }
    return SigningKey::fromSeed(seed);
}

void
writeKeySeedHex
(
    const std::filesystem::path &path,
    uint8_t                      base
)
{
    std::array<uint8_t, 32> seed{};
    for (size_t i = 0; i < seed.size(); ++i)
    {
        seed[i] = static_cast<uint8_t>(base + i);
    }
    const std::string text = toHex(seed) + "\n";
    writeFile(
        path.string(),
        std::span<const uint8_t>(
            reinterpret_cast<const uint8_t *>(text.data()), text.size()
        )
    );
}

/** @brief ByteTransport that answers any request with a fixed error status. */
class ErrorStatusTransport : public ByteTransport
{
  public:
    explicit ErrorStatusTransport(
        embrBootStatus_t status
    )
    : m_status(status)
    {
        embrBootDecoderInit(&m_decoder);
    }

    void write(
        std::span<const uint8_t> data
    ) override
    {
        embrBootDecoderFeed(
            &m_decoder, data.data(), data.size(), &onFrame, this
        );
    }

    size_t read(
        std::span<uint8_t> buffer,
        std::chrono::milliseconds /*timeout*/
    ) override
    {
        const size_t n = std::min(buffer.size(), m_rx.size());
        for (size_t i = 0; i < n; ++i)
        {
            buffer[i] = m_rx.front();
            m_rx.pop_front();
        }
        return n;
    }

    void sleep(
        std::chrono::milliseconds /*duration*/
    ) override
    {
    }

  private:
    static void onFrame(
        const embrBootFrame_t *pFrame,
        void                  *pUserData
    )
    {
        auto &self = *static_cast<ErrorStatusTransport *>(pUserData);
        const std::array<uint8_t, 1> payload{
            static_cast<uint8_t>(self.m_status),
        };
        std::array<uint8_t, EMBR_BOOT_MAX_ENCODED_FRAME> encoded{};
        size_t                                           len = 0;
        (void)embrBootFrameEncode(
            static_cast<uint8_t>(pFrame->type | EMBR_BOOT_RESPONSE_BIT),
            pFrame->seq, payload.data(), static_cast<uint16_t>(payload.size()),
            encoded.data(), encoded.size(), &len
        );
        self.m_rx.insert(
            self.m_rx.end(), encoded.begin(),
            encoded.begin() + static_cast<std::ptrdiff_t>(len)
        );
    }

    embrBootStatus_t    m_status;
    embrBootDecoder_t   m_decoder{};
    std::deque<uint8_t> m_rx;
};

/** @brief Wraps a ByteTransport and drops the connection after N writes. */
class DroppingTransport : public ByteTransport
{
  public:
    DroppingTransport(
        ByteTransport &inner,
        int            dropAfterWrites
    )
    : m_inner(inner), m_dropAfter(dropAfterWrites)
    {
    }

    void write(
        std::span<const uint8_t> data
    ) override
    {
        if (++m_writes > m_dropAfter)
        {
            throw TransportClosed("simulated link drop");
        }
        m_inner.write(data);
    }

    size_t read(
        std::span<uint8_t>        buffer,
        std::chrono::milliseconds timeout
    ) override
    {
        return m_inner.read(buffer, timeout);
    }

    void sleep(
        std::chrono::milliseconds duration
    ) override
    {
        m_inner.sleep(duration);
    }

  private:
    ByteTransport &m_inner;
    int            m_dropAfter = 0;
    int            m_writes    = 0;
};

TEST(
    ToolCommands,
    HexFileAndStageNameHelpers
)
{
    EXPECT_EQ(toHex({}), "");
    const std::array<uint8_t, 4> bytes{0x00, 0x0A, 0xDE, 0xFF};
    EXPECT_EQ(toHex(bytes), "000adeff");

    const auto filePath = tempDir() / "roundtrip.bin";
    writeFile(filePath.string(), bytes);
    EXPECT_EQ(
        readFile(filePath.string()),
        (std::vector<uint8_t>{0x00, 0x0A, 0xDE, 0xFF})
    );
    std::filesystem::remove(filePath);

    EXPECT_THROW(
        (void)readFile((tempDir() / "does_not_exist.bin").string()),
        std::runtime_error
    );
    EXPECT_THROW(
        writeFile((tempDir() / "missing_subdir" / "out.bin").string(), bytes),
        std::runtime_error
    );

    EXPECT_STREQ(stageName(UpdateStage::Checking), "checking");
    EXPECT_STREQ(
        stageName(UpdateStage::WaitingForConsent), "waiting-for-consent"
    );
    EXPECT_STREQ(stageName(UpdateStage::Erasing), "erasing");
    EXPECT_STREQ(stageName(UpdateStage::Writing), "writing");
    EXPECT_STREQ(stageName(UpdateStage::Verifying), "verifying");
    EXPECT_STREQ(stageName(UpdateStage::Rebooting), "rebooting");
    EXPECT_STREQ(stageName(UpdateStage::Done), "done");
}

TEST(
    ToolCommands,
    KeygenAndPubkey
)
{
    // Keygen printing seed to stdout.
    std::ostringstream outStdout;
    EXPECT_EQ(cmdKeygen(KeygenOptions{}, outStdout), 0);
    const std::string printed = outStdout.str();
    EXPECT_NE(printed.find("seed="), std::string::npos);
    EXPECT_NE(printed.find("public_key="), std::string::npos);

    // Keygen writing seed to a file, then pubkey verifying it.
    const auto         seedPath = tempDir() / "generated.key";
    std::ostringstream outFile;
    EXPECT_EQ(cmdKeygen(KeygenOptions{seedPath.string()}, outFile), 0);
    const std::string keygenOut = outFile.str();
    EXPECT_EQ(keygenOut.find("seed="), std::string::npos);
    EXPECT_NE(keygenOut.find("public_key="), std::string::npos);

    std::ostringstream pubOut;
    EXPECT_EQ(cmdPublicKey(PubkeyOptions{seedPath.string()}, pubOut), 0);
    EXPECT_EQ(pubOut.str(), keygenOut);

    std::filesystem::remove(seedPath);
}

TEST(
    ToolCommands,
    PackAndInspectSignedAndUnsigned
)
{
    const auto dir       = tempDir();
    const auto keyPath   = dir / "pack_key.hex";
    const auto wrongKey  = dir / "wrong_key.hex";
    const auto binPath   = dir / "app.bin";
    const auto signedPkg = dir / "signed.embr";
    const auto unsignPkg = dir / "unsigned.embr";

    writeKeySeedHex(keyPath, 0x11);
    writeKeySeedHex(wrongKey, 0x77);
    const auto body = refAppBody(2048, sim::AppKind::Good, 1);
    writeFile(binPath.string(), body);

    PackOptions signedOpts;
    signedOpts.input            = binPath.string();
    signedOpts.output           = signedPkg.string();
    signedOpts.version          = "1.2.3";
    signedOpts.keyPath          = keyPath.string();
    signedOpts.keyId            = 0;
    signedOpts.boardId          = EMBR_REF_BOARD_ID;
    signedOpts.loadAddress      = EMBR_REF_APP_LOAD_ADDRESS;
    signedOpts.minProtocolMinor = 0;
    signedOpts.gitSha           = "deadbeef01234567";

    std::ostringstream packOut;
    EXPECT_EQ(cmdPack(signedOpts, packOut), 0);
    EXPECT_NE(packOut.str().find("version=1.2.3"), std::string::npos);
    EXPECT_NE(packOut.str().find("signed=yes"), std::string::npos);

    std::ostringstream inspectValid;
    EXPECT_EQ(
        cmdInspect(
            InspectOptions{signedPkg.string(), keyPath.string()}, inspectValid
        ),
        0
    );
    EXPECT_NE(inspectValid.str().find("version=1.2.3"), std::string::npos);
    EXPECT_NE(inspectValid.str().find("board_id=0xf411e01"), std::string::npos);
    EXPECT_NE(inspectValid.str().find("signed=yes"), std::string::npos);
    EXPECT_NE(inspectValid.str().find("signature=valid"), std::string::npos);

    std::ostringstream inspectInvalid;
    EXPECT_EQ(
        cmdInspect(
            InspectOptions{signedPkg.string(), wrongKey.string()},
            inspectInvalid
        ),
        0
    );
    EXPECT_NE(
        inspectInvalid.str().find("signature=invalid"), std::string::npos
    );

    // Unsigned package and inspect without --key.
    PackOptions unsignedOpts = signedOpts;
    unsignedOpts.output      = unsignPkg.string();
    unsignedOpts.keyPath.clear();
    unsignedOpts.gitSha.clear();

    std::ostringstream unsignedOut;
    EXPECT_EQ(cmdPack(unsignedOpts, unsignedOut), 0);
    EXPECT_NE(unsignedOut.str().find("signed=no"), std::string::npos);

    std::ostringstream inspectUnsigned;
    EXPECT_EQ(
        cmdInspect(InspectOptions{unsignPkg.string(), ""}, inspectUnsigned), 0
    );
    EXPECT_NE(inspectUnsigned.str().find("signed=no"), std::string::npos);
    EXPECT_EQ(inspectUnsigned.str().find("signature="), std::string::npos);

    std::filesystem::remove(keyPath);
    std::filesystem::remove(wrongKey);
    std::filesystem::remove(binPath);
    std::filesystem::remove(signedPkg);
    std::filesystem::remove(unsignPkg);
}

TEST(
    ToolCommands,
    InfoUpdateResumeAndRebootAgainstSimDevice
)
{
    const auto dir        = tempDir();
    const auto keyPath    = dir / "sim_key.hex";
    const auto badKeyPath = dir / "sim_bad_key.hex";
    const auto binPath    = dir / "sim_app.bin";
    const auto pkgPath    = dir / "sim_good.embr";
    const auto badPkgPath = dir / "sim_bad.embr";

    writeKeySeedHex(keyPath, 0x11);
    writeKeySeedHex(badKeyPath, 0x77);
    const auto body = refAppBody(16384, sim::AppKind::Good, 3);
    writeFile(binPath.string(), body);

    PackOptions opts;
    opts.input       = binPath.string();
    opts.output      = pkgPath.string();
    opts.version     = "2.1.0";
    opts.keyPath     = keyPath.string();
    opts.boardId     = EMBR_REF_BOARD_ID;
    opts.loadAddress = EMBR_REF_APP_LOAD_ADDRESS;
    std::ostringstream discard;
    ASSERT_EQ(cmdPack(opts, discard), 0);

    opts.output  = badPkgPath.string();
    opts.keyPath = badKeyPath.string();
    ASSERT_EQ(cmdPack(opts, discard), 0);

    sim::SimDevice::Options devOpts = refBoardOptions();
    devOpts.keys.emplace_back(0, makeSeedKey(0x11).publicKey);
    sim::SimDevice device(devOpts);
    device.powerOn();

    sim::SimTransport transport(device);
    BootloaderClient  client(transport);

    // info
    std::ostringstream infoOut;
    EXPECT_EQ(cmdInfo(client, infoOut), 0);
    EXPECT_NE(infoOut.str().find("protocol=1."), std::string::npos);
    EXPECT_NE(infoOut.str().find("board_id=0xf411e01"), std::string::npos);
    EXPECT_NE(infoOut.str().find("state=idle"), std::string::npos);

    // Refused package (wrong key)
    UpdaterOptions updOpts;
    updOpts.bReboot = false;
    std::ostringstream badOut;
    EXPECT_EQ(cmdUpdate(client, badPkgPath.string(), updOpts, badOut), 1);
    EXPECT_NE(badOut.str().find("result=error"), std::string::npos);
    EXPECT_NE(badOut.str().find("error=bad-signature"), std::string::npos);

    // Mid-update dropped link followed by resume
    {
        DroppingTransport  dropping(transport, 8);
        BootloaderClient   dropClient(dropping);
        std::ostringstream dropOut;
        EXPECT_EQ(cmdUpdate(dropClient, pkgPath.string(), updOpts, dropOut), 1);
        EXPECT_NE(dropOut.str().find("error=transport"), std::string::npos);
    }

    std::ostringstream resumeOut;
    EXPECT_EQ(cmdUpdate(client, pkgPath.string(), updOpts, resumeOut), 0);
    EXPECT_NE(
        resumeOut.str().find("progress stage=writing"), std::string::npos
    );
    EXPECT_NE(resumeOut.str().find("result=ok"), std::string::npos);
    EXPECT_NE(resumeOut.str().find("resumed=yes"), std::string::npos);

    // reboot --stay keeps bootloader running; reboot launches app
    std::ostringstream stayOut;
    EXPECT_EQ(cmdReboot(client, true, stayOut), 0);
    EXPECT_EQ(stayOut.str(), "status=OK\n");
    device.run(10);
    EXPECT_EQ(device.mode(), sim::SimDevice::Mode::Bootloader);

    std::ostringstream appOut;
    EXPECT_EQ(cmdReboot(client, false, appOut), 0);
    EXPECT_EQ(appOut.str(), "status=OK\n");
    device.run(10);
    EXPECT_EQ(device.mode(), sim::SimDevice::Mode::App);
    EXPECT_EQ(device.appVersion(), 0x02010000U);

    std::filesystem::remove(keyPath);
    std::filesystem::remove(badKeyPath);
    std::filesystem::remove(binPath);
    std::filesystem::remove(pkgPath);
    std::filesystem::remove(badPkgPath);
}

TEST(
    ToolCommands,
    InfoAndRebootPropagateDeviceErrors
)
{
    ErrorStatusTransport errTransport(EMBR_BOOT_ERR_BAD_STATE);
    BootloaderClient     client(errTransport);

    std::ostringstream infoOut;
    EXPECT_EQ(cmdInfo(client, infoOut), 1);
    EXPECT_EQ(infoOut.str(), "status=BAD_STATE\n");

    std::ostringstream rebootOut;
    EXPECT_EQ(cmdReboot(client, false, rebootOut), 1);
    EXPECT_EQ(rebootOut.str(), "status=BAD_STATE\n");
}

TEST(
    ToolCommands,
    UnsignedUpdateWithConsentReportsConsented
)
{
    const auto dir     = tempDir();
    const auto binPath = dir / "consent_app.bin";
    const auto pkgPath = dir / "consent.embr";
    writeFile(binPath.string(), refAppBody(2048, sim::AppKind::Good, 9));

    PackOptions opts;
    opts.input       = binPath.string();
    opts.output      = pkgPath.string();
    opts.version     = "0.5.0";
    opts.boardId     = EMBR_REF_BOARD_ID;
    opts.loadAddress = EMBR_REF_APP_LOAD_ADDRESS;
    std::ostringstream discard;
    ASSERT_EQ(cmdPack(opts, discard), 0);

    sim::SimDevice::Options devOpts = refBoardOptions();
    devOpts.consentPressAfterMs     = 10U;
    sim::SimDevice device(devOpts);
    device.powerOn();

    sim::SimTransport transport(device);
    BootloaderClient  client(transport);
    UpdaterOptions    updOpts;
    updOpts.bReboot = false;
    std::ostringstream out;
    EXPECT_EQ(cmdUpdate(client, pkgPath.string(), updOpts, out), 0);
    EXPECT_NE(out.str().find("result=ok"), std::string::npos);
    EXPECT_NE(out.str().find("consented=yes"), std::string::npos);

    std::filesystem::remove(binPath);
    std::filesystem::remove(pkgPath);
}

} // namespace

} // namespace embr::boot::tool
