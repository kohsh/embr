/**
 * @file ToolCommands.h
 * @brief Individual command implementations for `embr_boot_tool`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include "ToolOptions.h"

#include <embr/boot/update/BootloaderClient.h>
#include <embr/boot/update/Updater.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <iosfwd>
#include <span>
#include <string>
#include <vector>

namespace embr::boot::tool
{

/** @brief Encodes @p bytes as lowercase hexadecimal. */
std::string toHex(std::span<const uint8_t> bytes);

/** @brief Reads the entire file at @p path. @throws std::runtime_error */
std::vector<uint8_t> readFile(const std::string &path);

/** @brief Reads the entire file at @p path as text. @throws std::runtime_error */
std::string readText(const std::string &path);

/** @brief Writes @p bytes to @p path. @throws std::runtime_error */
void writeFile(const std::string &path, std::span<const uint8_t> bytes);

/** @brief Human-readable label for an UpdateStage. */
const char *stageName(UpdateStage stage);

/** @brief Runs `keygen`: generates an Ed25519 seed and prints its public key. */
int cmdKeygen(const KeygenOptions &options, std::ostream &out);

/** @brief Runs `pubkey`: prints the public key for a seed file. */
int cmdPublicKey(const PubkeyOptions &options, std::ostream &out);

/** @brief Runs `pack`: builds a `.embr` package from a raw app binary. */
int cmdPack(const PackOptions &options, std::ostream &out);

/** @brief Runs `inspect`: verifies a package and prints its header fields. */
int cmdInspect(const InspectOptions &options, std::ostream &out);

/** @brief Runs `info`: queries the bootloader and prints its info line. */
int cmdInfo(BootloaderClient &client, std::ostream &out);

/** @brief Runs `update`: uploads @p packagePath to @p client with progress. */
int cmdUpdate(
    BootloaderClient     &client,
    const std::string    &packagePath,
    const UpdaterOptions &options,
    std::ostream         &out
);

/** @brief Runs `reboot`: restarts the bootloader into the app or into itself. */
int cmdReboot(BootloaderClient &client, bool bStay, std::ostream &out);

} // namespace embr::boot::tool
