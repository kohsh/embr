/**
 * @file ToolOptions.cpp
 * @brief Command-line option parser for `embr_boot_tool`.
 */

/* ==== Library Includes ==================================================== */
#include "ToolOptions.h"

#include <CLI/CLI.hpp>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <ostream>
#include <string>

namespace embr::boot::tool
{

namespace
{

void
addIdentityOptions
(
    CLI::App                        *pSub,
    embr::link::SerialMatchCriteria &identity,
    const char                      *pWhose
)
{
    pSub->add_option(
        "--usb-manufacturer", identity.manufacturer,
        std::string("Find the port by ") + pWhose +
            " USB manufacturer string (instead of --port)"
    );
    pSub->add_option(
        "--usb-product", identity.product,
        std::string("... its USB product string")
    );
    pSub->add_option(
        "--usb-serial-prefix", identity.serialPrefix,
        std::string("... the start of its USB serial number")
    );
}

void
addPortOptions
(
    CLI::App    *pSub,
    PortOptions &opts
)
{
    pSub->add_option("--port", opts.port, "Serial port, or tcp:HOST:PORT");
    addIdentityOptions(pSub, opts.identity, "the bootloader's");
    pSub->add_option(
        "--open-wait-ms", opts.openWaitMs,
        "Keep trying to open the port this long"
    );
    pSub->add_option(
        "--response-timeout-ms", opts.responseTimeoutMs,
        "How long to wait for each response (raise it for emulators)"
    );
    pSub->add_option(
        "--emulator-clock", opts.emulatorClock,
        "For tests on an emulator: tcp:HOST:PORT of Embr's Renode USB "
        "model's command port; the waits count the emulated time"
    );
    pSub->add_option(
        "--answer-times", opts.answerTimes,
        "For tests on an emulator, with --emulator-clock: add each "
        "command's longest answer, in the emulated time, to this file"
    );
}

CLI::App *
addPackSubcommand
(
    CLI::App    &cli,
    PackOptions &pack
)
{
    auto *pPack = cli.add_subcommand(
        "pack", "Make a .embr package from an app's raw binary"
    );
    pPack
        ->add_option(
            "--in", pack.input, "The app's .bin, linked at the load address"
        )
        ->required();
    pPack->add_option("--out", pack.output, "The package to write")->required();
    pPack->add_option("--version", pack.version, "major.minor.patch");
    pPack->add_option(
        "--key", pack.keyPath, "Seed file to sign with (unsigned without)"
    );
    pPack->add_option("--key-id", pack.keyId, "The bootloader key slot's id");
    pPack
        ->add_option(
            "--board-id", pack.boardId, "The board id the bootloader checks"
        )
        ->required();
    pPack->add_option("--load-address", pack.loadAddress, "Where the body runs")
        ->required();
    pPack->add_option(
        "--min-protocol-minor", pack.minProtocolMinor,
        "The oldest bootloader protocol minor it needs"
    );
    pPack->add_option(
        "--git-sha", pack.gitSha, "Commit (hex), recorded in the header"
    );
    return pPack;
}

CLI::App *
addUpdateSubcommand
(
    CLI::App             &cli,
    UpdateCommandOptions &update,
    bool                 &bNoReboot,
    int                  &consentSeconds
)
{
    auto *pUpdate =
        cli.add_subcommand("update", "Update a device in update mode");
    addPortOptions(pUpdate, update.port);
    pUpdate->add_option("package", update.packagePath)->required();
    pUpdate->add_flag(
        "--force-erase", update.updater.bForceErase,
        "Erase even if the upload could resume"
    );
    pUpdate->add_flag(
        "--no-reboot", bNoReboot, "Stay in the bootloader afterwards"
    );
    pUpdate->add_flag(
        "--no-host-checks", update.updater.bSkipHostChecks,
        "Send even what this computer would refuse, to test the device's checks"
    );
    pUpdate->add_option(
        "--consent-seconds", consentSeconds,
        "How long to wait for the update button"
    );
    return pUpdate;
}

} // namespace

/* ==== Public Function Implementations ===================================== */

ParseResult
parseToolArgs
(
    int                argc,
    const char *const *ppArgv,
    std::ostream      &out,
    std::ostream      &err
)
{
    CLI::App cli{"Embr Boot tool: keys, packages and bootloader updates"};
    cli.require_subcommand(1);

    ParsedCommand parsed;

    auto *pKeygen = cli.add_subcommand(
        "keygen", "Make an Ed25519 signing key (a 32-byte seed)"
    );
    pKeygen->add_option(
        "--out", parsed.keygen.outPath,
        "Write the seed (hex) here instead of printing it"
    );

    auto *pPub =
        cli.add_subcommand("pubkey", "Print the public key of a seed file");
    pPub->add_option(
            "--key", parsed.pubkey.keyPath, "Seed file (64 hex digits)"
    )
        ->required();

    const auto *pPack = addPackSubcommand(cli, parsed.pack);

    auto *pInspect =
        cli.add_subcommand("inspect", "Check a package and print its header");
    pInspect->add_option("package", parsed.inspect.packagePath)->required();
    pInspect->add_option(
        "--key", parsed.inspect.keyPath,
        "Also check the signature against this seed's key"
    );

    auto *pInfo =
        cli.add_subcommand("info", "Ask the bootloader what it holds");
    addPortOptions(pInfo, parsed.info);

    bool        bNoReboot      = false;
    int         consentSeconds = 70;
    const auto *pUpdate =
        addUpdateSubcommand(cli, parsed.update, bNoReboot, consentSeconds);

    auto *pReboot = cli.add_subcommand(
        "reboot", "Restart the device (into the app, or --stay)"
    );
    addPortOptions(pReboot, parsed.reboot.port);
    pReboot->add_flag(
        "--stay", parsed.reboot.bStay, "Restart into the bootloader"
    );

    auto *pEnter = cli.add_subcommand(
        "enter", "Ask a running app to restart into its bootloader"
    );
    pEnter->add_option("--port", parsed.enter.port, "The app's serial port");
    addIdentityOptions(pEnter, parsed.enter.identity, "the app's");
    pEnter->add_option(
        "--open-wait-ms", parsed.enter.openWaitMs,
        "Wait this long for a port that matches the identity"
    );

    try
    {
        cli.parse(argc, ppArgv);
    }
    catch (const CLI::ParseError &e)
    {
        return ParseResult{
            .command  = std::nullopt,
            .exitCode = cli.exit(e, out, err),
        };
    }

    if (pKeygen->parsed())
    {
        parsed.command = Command::Keygen;
    }
    else if (pPub->parsed())
    {
        parsed.command = Command::Pubkey;
    }
    else if (pPack->parsed())
    {
        parsed.command = Command::Pack;
    }
    else if (pInspect->parsed())
    {
        parsed.command = Command::Inspect;
    }
    else if (pInfo->parsed())
    {
        parsed.command = Command::Info;
    }
    else if (pUpdate->parsed())
    {
        parsed.command                = Command::Update;
        parsed.update.updater.bReboot = !bNoReboot;
        parsed.update.updater.consentTimeout =
            std::chrono::seconds(consentSeconds);
    }
    else if (pReboot->parsed())
    {
        parsed.command = Command::Reboot;
    }
    else if (pEnter->parsed())
    {
        parsed.command = Command::Enter;
    }
    return ParseResult{
        .command  = std::move(parsed),
        .exitCode = 0,
    };
}

} // namespace embr::boot::tool
