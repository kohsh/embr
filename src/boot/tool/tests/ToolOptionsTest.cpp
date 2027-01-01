/**
 * @file ToolOptionsTest.cpp
 * @brief Unit tests for embr_boot_tool command-line option parsing.
 */

/* ==== Application Includes ================================================ */
#include "ToolOptions.h"

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <chrono>
#include <sstream>
#include <string>
#include <vector>

namespace embr::boot::tool
{

namespace
{

struct ParsedOut
{
    ParseResult result;
    std::string out;
    std::string err;
};

ParsedOut
parse
(
    std::initializer_list<const char *> args
)
{
    std::vector<const char *> argv;
    argv.push_back("embr_boot_tool");
    argv.insert(argv.end(), args.begin(), args.end());

    std::ostringstream out;
    std::ostringstream err;
    auto               result =
        parseToolArgs(static_cast<int>(argv.size()), argv.data(), out, err);
    return ParsedOut{
        .result = std::move(result),
        .out    = out.str(),
        .err    = err.str(),
    };
}

TEST(
    ToolOptions,
    KeygenDefaultsAndOutOption
)
{
    const auto def = parse({"keygen"});
    ASSERT_TRUE(def.result.command.has_value());
    EXPECT_EQ(def.result.exitCode, 0);
    EXPECT_EQ(def.result.command->command, Command::Keygen);
    EXPECT_TRUE(def.result.command->keygen.outPath.empty());

    const auto withOut = parse({"keygen", "--out", "my.key"});
    ASSERT_TRUE(withOut.result.command.has_value());
    EXPECT_EQ(withOut.result.command->command, Command::Keygen);
    EXPECT_EQ(withOut.result.command->keygen.outPath, "my.key");
}

TEST(
    ToolOptions,
    PubkeyRequiresKey
)
{
    const auto ok = parse({"pubkey", "--key", "seed.hex"});
    ASSERT_TRUE(ok.result.command.has_value());
    EXPECT_EQ(ok.result.command->command, Command::Pubkey);
    EXPECT_EQ(ok.result.command->pubkey.keyPath, "seed.hex");

    const auto missing = parse({"pubkey"});
    EXPECT_FALSE(missing.result.command.has_value());
    EXPECT_NE(missing.result.exitCode, 0);
    EXPECT_NE(missing.err.find("--key"), std::string::npos);
}

TEST(
    ToolOptions,
    PackDefaultsAllOptionsAndRequiredErrors
)
{
    const auto minimal = parse(
        {
            "pack",
            "--in",
            "app.bin",
            "--out",
            "app.embr",
            "--board-id",
            "0x0F411E01",
            "--load-address",
            "0x08010200",
        }
    );
    ASSERT_TRUE(minimal.result.command.has_value());
    EXPECT_EQ(minimal.result.command->command, Command::Pack);
    EXPECT_EQ(minimal.result.command->pack.input, "app.bin");
    EXPECT_EQ(minimal.result.command->pack.output, "app.embr");
    EXPECT_EQ(minimal.result.command->pack.version, "0.0.1");
    EXPECT_TRUE(minimal.result.command->pack.keyPath.empty());
    EXPECT_EQ(minimal.result.command->pack.keyId, 0U);
    EXPECT_EQ(minimal.result.command->pack.boardId, 0x0F411E01U);
    EXPECT_EQ(minimal.result.command->pack.loadAddress, 0x08010200U);
    EXPECT_EQ(minimal.result.command->pack.minProtocolMinor, 0U);
    EXPECT_TRUE(minimal.result.command->pack.gitSha.empty());

    const auto full = parse(
        {
            "pack",       "--in",
            "app.bin",    "--out",
            "app.embr",   "--version",
            "2.3.4",      "--key",
            "sign.hex",   "--key-id",
            "3",          "--board-id",
            "0x11223344", "--load-address",
            "0x10011200", "--min-protocol-minor",
            "2",          "--git-sha",
            "deadbeef",
        }
    );
    ASSERT_TRUE(full.result.command.has_value());
    EXPECT_EQ(full.result.command->pack.version, "2.3.4");
    EXPECT_EQ(full.result.command->pack.keyPath, "sign.hex");
    EXPECT_EQ(full.result.command->pack.keyId, 3U);
    EXPECT_EQ(full.result.command->pack.boardId, 0x11223344U);
    EXPECT_EQ(full.result.command->pack.loadAddress, 0x10011200U);
    EXPECT_EQ(full.result.command->pack.minProtocolMinor, 2U);
    EXPECT_EQ(full.result.command->pack.gitSha, "deadbeef");

    const auto noBoard = parse(
        {
            "pack",
            "--in",
            "app.bin",
            "--out",
            "app.embr",
            "--load-address",
            "0x08010200",
        }
    );
    EXPECT_FALSE(noBoard.result.command.has_value());
    EXPECT_NE(noBoard.result.exitCode, 0);
    EXPECT_NE(noBoard.err.find("--board-id"), std::string::npos);

    const auto badNumber = parse(
        {
            "pack",
            "--in",
            "app.bin",
            "--out",
            "app.embr",
            "--board-id",
            "not_a_number",
            "--load-address",
            "0x08010200",
        }
    );
    EXPECT_FALSE(badNumber.result.command.has_value());
    EXPECT_NE(badNumber.result.exitCode, 0);
}

TEST(
    ToolOptions,
    InspectRequiredAndOptionalKey
)
{
    const auto plain = parse({"inspect", "app.embr"});
    ASSERT_TRUE(plain.result.command.has_value());
    EXPECT_EQ(plain.result.command->command, Command::Inspect);
    EXPECT_EQ(plain.result.command->inspect.packagePath, "app.embr");
    EXPECT_TRUE(plain.result.command->inspect.keyPath.empty());

    const auto withKey = parse({"inspect", "app.embr", "--key", "seed.hex"});
    ASSERT_TRUE(withKey.result.command.has_value());
    EXPECT_EQ(withKey.result.command->inspect.packagePath, "app.embr");
    EXPECT_EQ(withKey.result.command->inspect.keyPath, "seed.hex");

    const auto missing = parse({"inspect"});
    EXPECT_FALSE(missing.result.command.has_value());
    EXPECT_NE(missing.result.exitCode, 0);
    EXPECT_NE(missing.err.find("package"), std::string::npos);
}

TEST(
    ToolOptions,
    InfoPortAndEmulatorOptions
)
{
    const auto def = parse({"info", "--port", "tcp:127.0.0.1:4242"});
    ASSERT_TRUE(def.result.command.has_value());
    EXPECT_EQ(def.result.command->command, Command::Info);
    EXPECT_EQ(def.result.command->info.port, "tcp:127.0.0.1:4242");
    EXPECT_EQ(def.result.command->info.openWaitMs, 5000);
    EXPECT_EQ(def.result.command->info.responseTimeoutMs, 500);
    EXPECT_TRUE(def.result.command->info.emulatorClock.empty());
    EXPECT_TRUE(def.result.command->info.answerTimes.empty());

    const auto full = parse(
        {
            "info",
            "--usb-manufacturer",
            "Embr",
            "--usb-product",
            "Bootloader",
            "--usb-serial-prefix",
            "SN01",
            "--open-wait-ms",
            "1234",
            "--response-timeout-ms",
            "2500",
            "--emulator-clock",
            "tcp:127.0.0.1:5001",
            "--answer-times",
            "times.txt",
        }
    );
    ASSERT_TRUE(full.result.command.has_value());
    EXPECT_EQ(full.result.command->info.identity.manufacturer, "Embr");
    EXPECT_EQ(full.result.command->info.identity.product, "Bootloader");
    EXPECT_EQ(full.result.command->info.identity.serialPrefix, "SN01");
    EXPECT_EQ(full.result.command->info.openWaitMs, 1234);
    EXPECT_EQ(full.result.command->info.responseTimeoutMs, 2500);
    EXPECT_EQ(full.result.command->info.emulatorClock, "tcp:127.0.0.1:5001");
    EXPECT_EQ(full.result.command->info.answerTimes, "times.txt");
}

TEST(
    ToolOptions,
    UpdateDefaultsFlagsAndMissingPackage
)
{
    const auto def = parse({"update", "fw.embr", "--port", "COM3"});
    ASSERT_TRUE(def.result.command.has_value());
    EXPECT_EQ(def.result.command->command, Command::Update);
    EXPECT_EQ(def.result.command->update.packagePath, "fw.embr");
    EXPECT_EQ(def.result.command->update.port.port, "COM3");
    EXPECT_FALSE(def.result.command->update.updater.bForceErase);
    EXPECT_TRUE(def.result.command->update.updater.bReboot);
    EXPECT_FALSE(def.result.command->update.updater.bSkipHostChecks);
    EXPECT_EQ(
        def.result.command->update.updater.consentTimeout,
        std::chrono::seconds(70)
    );

    const auto flags = parse(
        {
            "update",
            "fw.embr",
            "--port",
            "tcp:127.0.0.1:9999",
            "--force-erase",
            "--no-reboot",
            "--no-host-checks",
            "--consent-seconds",
            "12",
        }
    );
    ASSERT_TRUE(flags.result.command.has_value());
    EXPECT_TRUE(flags.result.command->update.updater.bForceErase);
    EXPECT_FALSE(flags.result.command->update.updater.bReboot);
    EXPECT_TRUE(flags.result.command->update.updater.bSkipHostChecks);
    EXPECT_EQ(
        flags.result.command->update.updater.consentTimeout,
        std::chrono::seconds(12)
    );

    const auto missing = parse({"update", "--port", "COM3"});
    EXPECT_FALSE(missing.result.command.has_value());
    EXPECT_NE(missing.result.exitCode, 0);
}

TEST(
    ToolOptions,
    RebootAndEnterOptions
)
{
    const auto rebootDefault = parse({"reboot", "--port", "COM4"});
    ASSERT_TRUE(rebootDefault.result.command.has_value());
    EXPECT_EQ(rebootDefault.result.command->command, Command::Reboot);
    EXPECT_EQ(rebootDefault.result.command->reboot.port.port, "COM4");
    EXPECT_FALSE(rebootDefault.result.command->reboot.bStay);

    const auto rebootStay = parse({"reboot", "--port", "COM4", "--stay"});
    ASSERT_TRUE(rebootStay.result.command.has_value());
    EXPECT_TRUE(rebootStay.result.command->reboot.bStay);

    const auto enter = parse(
        {
            "enter",
            "--port",
            "COM5",
            "--usb-manufacturer",
            "Acme",
            "--usb-product",
            "App",
            "--usb-serial-prefix",
            "A1",
            "--open-wait-ms",
            "750",
        }
    );
    ASSERT_TRUE(enter.result.command.has_value());
    EXPECT_EQ(enter.result.command->command, Command::Enter);
    EXPECT_EQ(enter.result.command->enter.port, "COM5");
    EXPECT_EQ(enter.result.command->enter.identity.manufacturer, "Acme");
    EXPECT_EQ(enter.result.command->enter.identity.product, "App");
    EXPECT_EQ(enter.result.command->enter.identity.serialPrefix, "A1");
    EXPECT_EQ(enter.result.command->enter.openWaitMs, 750);
}

TEST(
    ToolOptions,
    ErrorsAndHelp
)
{
    const auto noSub = parse({});
    EXPECT_FALSE(noSub.result.command.has_value());
    EXPECT_NE(noSub.result.exitCode, 0);
    EXPECT_FALSE(noSub.err.empty());

    const auto badSub = parse({"bogus"});
    EXPECT_FALSE(badSub.result.command.has_value());
    EXPECT_NE(badSub.result.exitCode, 0);
    EXPECT_FALSE(badSub.err.empty());

    const auto badFlag = parse({"info", "--no-such-option"});
    EXPECT_FALSE(badFlag.result.command.has_value());
    EXPECT_NE(badFlag.result.exitCode, 0);
    EXPECT_NE(badFlag.err.find("--no-such-option"), std::string::npos);

    const auto help = parse({"--help"});
    EXPECT_FALSE(help.result.command.has_value());
    EXPECT_EQ(help.result.exitCode, 0);
    EXPECT_NE(help.out.find("keygen"), std::string::npos);
    EXPECT_NE(help.out.find("update"), std::string::npos);

    const auto subHelp = parse({"update", "--help"});
    EXPECT_FALSE(subHelp.result.command.has_value());
    EXPECT_EQ(subHelp.result.exitCode, 0);
    EXPECT_NE(subHelp.out.find("--no-host-checks"), std::string::npos);
}

} // namespace

} // namespace embr::boot::tool
