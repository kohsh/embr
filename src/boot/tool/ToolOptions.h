/**
 * @file ToolOptions.h
 * @brief Command-line option definitions and parser for `embr_boot_tool`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/Updater.h>
#include <embr/link/serial/SerialDiscovery.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

namespace embr::boot::tool
{

/** @brief Which subcommand was selected on the command line. */
enum class Command : uint8_t
{
    Keygen,
    Pubkey,
    Pack,
    Inspect,
    Info,
    Update,
    Reboot,
    Enter,
};

/** @brief Arguments for `keygen`. */
struct KeygenOptions
{
    std::string outPath;
};

/** @brief Arguments for `pubkey`. */
struct PubkeyOptions
{
    std::string keyPath;
};

/** @brief Arguments for `pack`. */
struct PackOptions
{
    std::string input;
    std::string output;
    std::string version = "0.0.1";
    std::string keyPath;
    unsigned    keyId            = 0;
    uint32_t    boardId          = 0U;
    uint32_t    loadAddress      = 0U;
    unsigned    minProtocolMinor = 0;
    std::string gitSha;
};

/** @brief Arguments for `inspect`. */
struct InspectOptions
{
    std::string packagePath;
    std::string keyPath;
};

/** @brief Connection and timing options shared by bootloader commands. */
struct PortOptions
{
    std::string                     port;
    embr::link::SerialMatchCriteria identity;
    int                             openWaitMs        = 5000;
    int                             responseTimeoutMs = 500;
    std::string                     emulatorClock;
    std::string                     answerTimes;
};

/** @brief Arguments for `update`. */
struct UpdateCommandOptions
{
    PortOptions    port;
    std::string    packagePath;
    UpdaterOptions updater;
};

/** @brief Arguments for `reboot`. */
struct RebootOptions
{
    PortOptions port;
    bool        bStay = false;
};

/** @brief Arguments for `enter`. */
struct EnterOptions
{
    std::string                     port;
    embr::link::SerialMatchCriteria identity;
    int                             openWaitMs = 5000;
};

/** @brief Fully parsed `embr_boot_tool` invocation. */
struct ParsedCommand
{
    Command              command = Command::Info;
    KeygenOptions        keygen;
    PubkeyOptions        pubkey;
    PackOptions          pack;
    InspectOptions       inspect;
    PortOptions          info;
    UpdateCommandOptions update;
    RebootOptions        reboot;
    EnterOptions         enter;
};

/**
 * @brief Outcome of parsing command-line arguments.
 *
 * When @c command is empty, CLI11 already wrote help or an error message to
 * the supplied streams and @c exitCode holds the exit status to return.
 */
struct ParseResult
{
    std::optional<ParsedCommand> command;
    int                          exitCode = 0;
};

/** @brief Parses @p argc / @p ppArgv into a ParsedCommand. */
ParseResult parseToolArgs(
    int                argc,
    const char *const *ppArgv,
    std::ostream      &out,
    std::ostream      &err
);

} // namespace embr::boot::tool
