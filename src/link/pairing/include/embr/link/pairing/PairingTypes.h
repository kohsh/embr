/**
 * @file PairingTypes.h
 * @ingroup embr_link_pairing
 * @brief The values `embr::link::PairingStore` hands out.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

namespace embr::link
{

/**
 * @brief An access token's length in bytes (256 bits).
 * @since link_pairing 1.0.0
 */
inline constexpr size_t kAccessTokenSize = 32U;

/** @brief Digits in a pairing code. @since link_pairing 1.0.0 */
inline constexpr size_t kPairingCodeDigits = 6U;

/** @brief Longest device name a store keeps, in bytes (UTF-8, cut at a
 *         character boundary).
 * @since link_pairing 1.0.0
 */
inline constexpr size_t kMaxDeviceNameLength = 64U;

/** @brief A paired client's access token (`kAccessTokenSize` bytes). */
using AccessToken = std::array<uint8_t, kAccessTokenSize>;

/**
 * @brief One paired client, as the host app lists it.
 * @since link_pairing 1.0.0
 */
struct PairedDevice
{
    std::string id;   /**< Random, stable; what `revoke()` takes. */
    std::string name; /**< What the client called itself when pairing. */
    std::chrono::system_clock::time_point pairedAt; /**< When it paired. */
    std::chrono::system_clock::time_point lastSeen; /**< Last authenticated. */
};

/**
 * @brief A pairing code the host app shows, until it expires or is used.
 * @since link_pairing 1.0.0
 */
struct PairingCode
{
    uint32_t                              code = 0U; /**< 0 to 999999. */
    std::chrono::system_clock::time_point expiresAt; /**< When it lapses. */

    /** @brief The code as six digits, e.g. `"042917"`. */
    [[nodiscard]] std::string text() const;
};

/**
 * @brief A successful pairing: the new device and the token it keeps.
 * @since link_pairing 1.0.0
 */
struct Pairing
{
    PairedDevice device; /**< The new paired device. */
    AccessToken token{}; /**< Sent to the client once; only its hash is kept. */
};

} // namespace embr::link
