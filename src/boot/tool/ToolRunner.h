/**
 * @file ToolRunner.h
 * @brief Top-level wiring, port resolution and transport opening for
 *        `embr_boot_tool`, with injectable hooks for unit tests.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include "ToolOptions.h"

#include <embr/boot/update/ByteTransport.h>
#include <embr/link/serial/SerialDiscovery.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

namespace embr::boot::tool
{

/** @brief External operations invoked by the tool; replaceable in tests. */
struct ToolHooks
{
    std::function<std::optional<embr::link::SerialPortInfo>(
        const embr::link::SerialMatchCriteria &
    )>
        detectSerialPort;
    std::function<std::unique_ptr<ByteTransport>(const std::string &)>
                                                           openTransport;
    std::function<void(const std::string &)>               touch1200;
    std::function<void(std::chrono::milliseconds)>         sleep;
    std::function<std::chrono::steady_clock::time_point()> now;
    std::ostream                                          *pOut = &std::cout;
    std::ostream                                          *pErr = &std::cerr;
};

/** @brief Production hooks backed by real serial discovery, sockets and stdio. */
ToolHooks defaultToolHooks();

/**
 * @brief @p port if given, else the port that best matches @p identity,
 *        waiting up to @p waitMs for one to appear (a device re-enumerates
 *        after a reset).
 */
std::string resolvePort(
    const std::string                     &port,
    const embr::link::SerialMatchCriteria &identity,
    int                                    waitMs,
    const ToolHooks                       &hooks
);

/** @brief Opens @p spec, retrying while a device re-enumerates. */
std::unique_ptr<ByteTransport>
openWithRetry(const std::string &spec, int waitMs, const ToolHooks &hooks);

/** @brief Runs a parsed command using @p hooks. */
int executeCommand(const ParsedCommand &parsed, const ToolHooks &hooks);

/** @brief Parses @p argc / @p ppArgv and runs the command using @p hooks. */
int runTool(int argc, const char *const *ppArgv, const ToolHooks &hooks);

/** @brief Parses @p argc / @p ppArgv and runs the command with default hooks. */
int runTool(int argc, const char *const *ppArgv);

} // namespace embr::boot::tool
