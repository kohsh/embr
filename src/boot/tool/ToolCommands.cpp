/**
 * @file ToolCommands.cpp
 * @brief Command implementations for `embr_boot_tool`.
 */

/* ==== Library Includes ==================================================== */
#include "ToolCommands.h"

#include <embr/boot/update/PackageBuilder.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <optional>
#include <ostream>
#include <random>
#include <sstream>
#include <stdexcept>

namespace embr::boot::tool
{

/* ==== Public Function Implementations ===================================== */

std::string
toHex
(
    std::span<const uint8_t> bytes
)
{
    std::ostringstream out;
    for (const uint8_t b : bytes)
    {
        out << std::hex << std::setw(2) << std::setfill('0')
            << static_cast<unsigned>(b);
    }
    return out.str();
}

std::vector<uint8_t>
readFile
(
    const std::string &path
)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        throw std::runtime_error("cannot open " + path);
    }
    return {std::istreambuf_iterator<char>(in),
            std::istreambuf_iterator<char>()};
}

std::string
readText
(
    const std::string &path
)
{
    const auto bytes = readFile(path);
    return {bytes.begin(), bytes.end()};
}

void
writeFile
(
    const std::string       &path,
    std::span<const uint8_t> bytes
)
{
    std::ofstream out(path, std::ios::binary);
    out.write(
        reinterpret_cast<const char *>(bytes.data()),
        static_cast<std::streamsize>(bytes.size())
    );
    if (!out)
    {
        throw std::runtime_error("cannot write " + path);
    }
}

const char *
stageName
(
    UpdateStage stage
)
{
    switch (stage)
    {
        case UpdateStage::Checking: return "checking";
        case UpdateStage::WaitingForConsent: return "waiting-for-consent";
        case UpdateStage::Erasing: return "erasing";
        case UpdateStage::Writing: return "writing";
        case UpdateStage::Verifying: return "verifying";
        case UpdateStage::Rebooting: return "rebooting";
        case UpdateStage::Done: return "done";
    }
    return "?";
}

int
cmdKeygen
(
    const KeygenOptions &options,
    std::ostream        &out
)
{
    std::random_device      rd;
    std::array<uint8_t, 32> seed{};
    for (auto &b : seed)
    {
        b = static_cast<uint8_t>(rd());
    }
    const auto key = SigningKey::fromSeed(seed);
    if (!options.outPath.empty())
    {
        const std::string text = toHex(seed) + "\n";
        writeFile(
            options.outPath,
            std::span(
                reinterpret_cast<const uint8_t *>(text.data()), text.size()
            )
        );
    }
    else
    {
        out << "seed=" << toHex(seed) << "\n";
    }
    out << "public_key=" << toHex(key.publicKey) << "\n";
    return 0;
}

int
cmdPublicKey
(
    const PubkeyOptions &options,
    std::ostream        &out
)
{
    const auto key = SigningKey::fromSeedHex(readText(options.keyPath));
    out << "public_key=" << toHex(key.publicKey) << "\n";
    return 0;
}

int
cmdPack
(
    const PackOptions &options,
    std::ostream      &out
)
{
    PackageInfo info;
    info.boardId          = options.boardId;
    info.loadAddress      = options.loadAddress;
    info.minProtocolMinor = static_cast<uint16_t>(options.minProtocolMinor);
    info.version          = PackageBuilder::parseVersion(options.version);
    for (size_t i                                                        = 0;
         i + 1 < options.gitSha.size() && i / 2 < info.gitSha.size(); i += 2)
    {
        info.gitSha[i / 2] = static_cast<uint8_t>(
            std::stoul(options.gitSha.substr(i, 2), nullptr, 16)
        );
    }
    std::optional<SigningKey> key;
    if (!options.keyPath.empty())
    {
        key = SigningKey::fromSeedHex(readText(options.keyPath));
    }
    const auto package = PackageBuilder::build(
        readFile(options.input), info, key, static_cast<uint8_t>(options.keyId)
    );
    writeFile(options.output, package.bytes());
    out << "package=" << options.output
        << " version=" << package.versionString()
        << " body_size=" << package.header().bodySize
        << " signed=" << (key ? "yes" : "no") << "\n";
    return 0;
}

int
cmdInspect
(
    const InspectOptions &options,
    std::ostream         &out
)
{
    const auto  package = Package::load(options.packagePath);
    const auto &h       = package.header();
    out << "version=" << package.versionString() << std::hex << " board_id=0x"
        << h.boardId << " load_address=0x" << h.loadAddress << std::dec
        << " body_size=" << h.bodySize
        << " signed=" << (package.isSigned() ? "yes" : "no")
        << " key_id=" << static_cast<unsigned>(h.keyId)
        << " body_hash=" << toHex(std::span(h.bodyHash, 32)) << "\n";
    if (!options.keyPath.empty())
    {
        const auto key = SigningKey::fromSeedHex(readText(options.keyPath));
        out << "signature="
            << (package.isSignedBy(key.publicKey) ? "valid" : "invalid")
            << "\n";
    }
    return 0;
}

int
cmdInfo
(
    BootloaderClient &client,
    std::ostream     &out
)
{
    const auto reply = client.getInfo();
    if (!reply.ok())
    {
        out << "status=" << Updater::statusName(reply.status) << "\n";
        return 1;
    }
    const auto &p = reply.value.prefix;
    out << "protocol=" << p.protocolMajor << "." << p.protocolMinor
        << " bootloader=" << Package::formatVersion(p.bootloaderVersion)
        << std::hex << " board_id=0x" << p.boardId << " slot=0x"
        << p.slotAddress << std::dec << " slot_size=" << p.slotSize
        << " state=" << Updater::stateName(p.state)
        << " reason=" << Updater::reasonName(p.entryReason)
        << " app_status=" << (p.appStatus & 0x0FU)
        << " trials_used=" << (p.appStatus >> 4U)
        << " upload_status=" << static_cast<unsigned>(p.uploadStatus)
        << " app_version=" << Package::formatVersion(p.appVersion)
        << " crash_count=" << static_cast<unsigned>(reply.value.crashCount)
        << std::hex << " last_fault=0x" << reply.value.lastFault
        << " option_bytes=0x" << p.optionBytes << std::dec
        << " uid=" << toHex(std::span(p.uid, sizeof p.uid)) << "\n";
    return 0;
}

int
cmdUpdate
(
    BootloaderClient     &client,
    const std::string    &packagePath,
    const UpdaterOptions &options,
    std::ostream         &out
)
{
    const auto  package = Package::load(packagePath);
    Updater     updater(client, options);
    std::string lastStage;
    int         lastPercent = -1;
    const auto  result      = updater.run(
        package,
        [&](const UpdateProgress &progress)
        {
            const std::string stage = stageName(progress.stage);
            const int         percent =
                progress.total
                    ? static_cast<int>(100ULL * progress.done / progress.total)
                    : 0;
            if (stage != lastStage || percent / 10 != lastPercent / 10)
            {
                out << "progress stage=" << stage << " percent=" << percent
                    << "\n"
                    << std::flush;
                lastStage   = stage;
                lastPercent = percent;
            }
        }
    );
    out << "result=" << (result.ok() ? "ok" : "error")
        << " error=" << Updater::errorName(result.error)
        << " device_status=" << Updater::statusName(result.deviceStatus)
        << " resumed=" << (result.bResumed ? "yes" : "no")
        << " consented=" << (result.bConsented ? "yes" : "no") << " message=\""
        << result.message << "\"\n";
    return result.ok() ? 0 : 1;
}

int
cmdReboot
(
    BootloaderClient &client,
    bool              bStay,
    std::ostream     &out
)
{
    const auto status =
        client.reboot(bStay ? EMBR_BOOT_REBOOT_STAY : EMBR_BOOT_REBOOT_APP);
    out << "status=" << Updater::statusName(status) << "\n";
    return status == EMBR_BOOT_OK ? 0 : 1;
}

} // namespace embr::boot::tool
