/**
 * @file SerialDiscovery.h
 * @brief Cross-platform USB CDC / serial port enumeration and name-based
 * device auto-detection.
 *
 * @defgroup embr_link_serial Link Serial (C++20)
 * @brief Serial ports for host programs: listing them with their USB strings,
 * watching them come and go, picking a product's port by its USB identity,
 * a serial `embr::link::ITransport`, and the 1200-baud touch.
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace embr::link
{

/**
 * @brief Metadata describing a single host serial / USB CDC port.
 * @since link_serial 1.0.0
 */
struct SerialPortInfo
{
    std::string port;     /**< OS device path (`COM5`, `/dev/cu.usbmodem...`,
                                `/dev/ttyACM0`). */
    uint16_t    vid = 0U; /**< USB Vendor ID (`0` if unavailable or non-USB). */
    uint16_t pid = 0U; /**< USB Product ID (`0` if unavailable or non-USB). */
    std::string manufacturer; /**< USB Manufacturer string. */
    std::string product;      /**< USB Product or friendly name. */
    std::string serialNumber; /**< USB Serial Number string. */
};

/**
 * @brief Advertised USB identity a caller wants to auto-detect.
 *
 * Supplied by the caller (the product's USB strings, the same ones its firmware
 * advertises)
 * so this library stays free of any device- or vendor-specific knowledge.
 * Matching is case-insensitive. An empty field never matches.
 * @since link_serial 1.0.0
 */
struct SerialMatchCriteria
{
    std::string manufacturer; /**< Substring of the USB Manufacturer string. */
    std::string product;      /**< Substring of the USB Product string. */
    std::string serialPrefix; /**< Prefix of the USB Serial Number string. */
};

/**
 * @brief Enumerates currently attached host serial / USB CDC ports.
 *
 * Uses native OS APIs with zero external dependencies:
 * - **Windows:** Win32 SetupAPI (`GUID_DEVINTERFACE_COMPORT` + PnP
 * hardware/serial IDs).
 * - **macOS:** IOKit (`IOSerialBSDClient` callout devices + parent USB device
 * descriptors).
 * - **Linux:** sysfs (`/sys/class/tty/` + parent USB attributes).
 *
 * @return List of discovered serial ports sorted by device path.
 * @since link_serial 1.0.0
 */
std::vector<SerialPortInfo> enumerateSerialPorts();

/**
 * @brief Scores how well a port's advertised names match @p criteria.
 *
 * Each matching field adds a fixed weight, and the weights are chosen so
 * every combination ranks distinctly (higher is preferred):
 *
 * | Matches                                | Score |
 * | :------------------------------------- | ----: |
 * | serial prefix + product + manufacturer | `100` |
 * | serial prefix + product                |  `80` |
 * | serial prefix + manufacturer           |  `65` |
 * | product + manufacturer                 |  `55` |
 * | serial prefix only                     |  `45` |
 * | product only                           |  `35` |
 * | manufacturer only                      |  `20` |
 * | nothing (or empty `port`)              |   `0` |
 *
 * VID/PID are deliberately ignored, so unrelated ports and debugger UARTs
 * (ST-Link, CMSIS-DAP, Bluetooth) score `0` unless they advertise the
 * requested names.
 *
 * @param info     Port metadata to evaluate.
 * @param criteria Names to look for.
 * @return Priority score (`0` = ignore).
 * @since link_serial 1.0.0
 */
int scoreSerialPort(
    const SerialPortInfo      &info,
    const SerialMatchCriteria &criteria
);

/**
 * @brief Selects the highest-scoring port in @p ports for @p criteria.
 *
 * Ties are broken lexicographically by `SerialPortInfo::port` for deterministic
 * behavior.
 *
 * @param ports    Candidate list (e.g. from @ref enumerateSerialPorts).
 * @param criteria Names to look for.
 * @return Best matching port, or `std::nullopt` if no candidate has a non-zero
 * score.
 * @since link_serial 1.0.0
 */
std::optional<SerialPortInfo> findBestSerialPort(
    const std::vector<SerialPortInfo> &ports,
    const SerialMatchCriteria         &criteria
);

/**
 * @brief Enumerates live host ports and returns the best match for
 * @p criteria.
 * @since link_serial 1.0.0
 */
std::optional<SerialPortInfo>
detectSerialPort(const SerialMatchCriteria &criteria);

/**
 * @brief Formats a human-readable one-line summary of a discovered serial port.
 * @since link_serial 1.0.0
 */
std::string formatSerialPortInfo(const SerialPortInfo &info);

} // namespace embr::link

/** @} */ /* end of embr_link_serial */
