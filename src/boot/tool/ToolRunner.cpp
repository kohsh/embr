/**
 * @file ToolRunner.cpp
 * @brief Top-level wiring, port resolution and transport opening for
 *        `embr_boot_tool`.
 */

/* ==== Library Includes ==================================================== */
#include "ToolRunner.h"

#include "AnswerTimes.h"
#include "EmulatorClock.h"
#include "ToolCommands.h"

#include <embr/boot/update/BootloaderClient.h>
#include <embr/boot/update/StreamTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <exception>
#include <memory>
#include <stdexcept>
#include <thread>

namespace embr::boot::tool
{

namespace
{

constexpr std::chrono::milliseconds kRetryDelay{200};

std::unique_ptr<ByteTransport>
openStreamTransport
(
    const std::string &spec
)
{
    return StreamTransport::open(spec);
}

void
sleepFor
(
    std::chrono::milliseconds duration
)
{
    std::this_thread::sleep_for(duration);
}

const PortOptions &
devicePortOptions
(
    const ParsedCommand &parsed
)
{
    switch (parsed.command)
    {
        case Command::Info: return parsed.info;
        case Command::Update: return parsed.update.port;
        case Command::Reboot: return parsed.reboot.port;
        default: throw std::logic_error("not a device command");
    }
}

int
executeDeviceCommand
(
    const ParsedCommand &parsed,
    const ToolHooks     &hooks
)
{
    const auto &portOpts = devicePortOptions(parsed);
    const auto  resolved = resolvePort(
        portOpts.port, portOpts.identity, portOpts.openWaitMs, hooks
    );
    const auto pTransport = openWithRetry(resolved, portOpts.openWaitMs, hooks);

    ClientOptions clientOptions;
    clientOptions.responseTimeout =
        std::chrono::milliseconds(portOpts.responseTimeoutMs);
    if (!portOpts.emulatorClock.empty())
    {
        const auto pClock =
            std::make_shared<EmulatorClock>(portOpts.emulatorClock);
        clientOptions.clock = [pClock]
        {
            return (*pClock)();
        };
    }

    // For tests on an emulator: each command's longest answer, in its time.
    std::unique_ptr<AnswerTimes> pTimes;
    if (clientOptions.clock && !portOpts.answerTimes.empty())
    {
        pTimes = std::make_unique<AnswerTimes>(
            *pTransport, clientOptions.clock, portOpts.answerTimes
        );
    }

    BootloaderClient client(
        pTimes ? static_cast<ByteTransport &>(*pTimes) : *pTransport,
        clientOptions
    );

    if (parsed.command == Command::Info)
    {
        return cmdInfo(client, *hooks.pOut);
    }
    if (parsed.command == Command::Update)
    {
        return cmdUpdate(
            client, parsed.update.packagePath, parsed.update.updater,
            *hooks.pOut
        );
    }
    return cmdReboot(client, parsed.reboot.bStay, *hooks.pOut);
}

} // namespace

/* ==== Public Function Implementations ===================================== */

ToolHooks
defaultToolHooks()
{
    return ToolHooks{
        .detectSerialPort = &embr::link::detectSerialPort,
        .openTransport    = &openStreamTransport,
        .touch1200        = &StreamTransport::touch1200,
        .sleep            = &sleepFor,
        .now              = &std::chrono::steady_clock::now,
        .pOut             = &std::cout,
        .pErr             = &std::cerr,
    };
}

std::string
resolvePort
(
    const std::string                     &port,
    const embr::link::SerialMatchCriteria &identity,
    int                                    waitMs,
    const ToolHooks                       &hooks
)
{
    if (!port.empty())
    {
        return port;
    }
    if (identity.manufacturer.empty() && identity.product.empty() &&
        identity.serialPrefix.empty())
    {
        throw std::runtime_error(
            "give --port, or the device's USB identity (--usb-manufacturer, "
            "--usb-product, --usb-serial-prefix)"
        );
    }
    const auto deadline = hooks.now() + std::chrono::milliseconds(waitMs);
    while (true)
    {
        const auto found = hooks.detectSerialPort(identity);
        if (found)
        {
            *hooks.pOut << "port=" << found->port << "\n";
            return found->port;
        }
        if (hooks.now() >= deadline)
        {
            throw std::runtime_error(
                "no serial port matches that USB identity"
            );
        }
        hooks.sleep(kRetryDelay);
    }
}

std::unique_ptr<ByteTransport>
openWithRetry
(
    const std::string &spec,
    int                waitMs,
    const ToolHooks   &hooks
)
{
    const auto deadline = hooks.now() + std::chrono::milliseconds(waitMs);
    while (true)
    {
        try
        {
            return hooks.openTransport(spec);
        }
        catch (const TransportClosed &)
        {
            if (hooks.now() >= deadline)
            {
                throw;
            }
            hooks.sleep(kRetryDelay);
        }
    }
}

int
executeCommand
(
    const ParsedCommand &parsed,
    const ToolHooks     &hooks
)
{
    switch (parsed.command)
    {
        case Command::Keygen: return cmdKeygen(parsed.keygen, *hooks.pOut);
        case Command::Pubkey: return cmdPublicKey(parsed.pubkey, *hooks.pOut);
        case Command::Pack: return cmdPack(parsed.pack, *hooks.pOut);
        case Command::Inspect: return cmdInspect(parsed.inspect, *hooks.pOut);
        case Command::Enter:
        {
            hooks.touch1200(resolvePort(
                parsed.enter.port, parsed.enter.identity,
                parsed.enter.openWaitMs, hooks
            ));
            *hooks.pOut << "result=ok\n";
            return 0;
        }
        case Command::Info:
        case Command::Update:
        case Command::Reboot: return executeDeviceCommand(parsed, hooks);
    }
    return 1;
}

int
runTool
(
    int                argc,
    const char *const *ppArgv,
    const ToolHooks   &hooks
)
{
    try
    {
        const auto parsed =
            parseToolArgs(argc, ppArgv, *hooks.pOut, *hooks.pErr);
        if (!parsed.command)
        {
            return parsed.exitCode;
        }
        return executeCommand(*parsed.command, hooks);
    }
    catch (const std::exception &e)
    {
        *hooks.pErr << "error: " << e.what() << "\n";
        *hooks.pOut << "result=error message=\"" << e.what() << "\"\n";
        return 1;
    }
    catch (...)
    {
        *hooks.pErr << "error: unexpected failure\n";
        return 1;
    }
}

int
runTool
(
    int                argc,
    const char *const *ppArgv
)
{
    return runTool(argc, ppArgv, defaultToolHooks());
}

} // namespace embr::boot::tool
