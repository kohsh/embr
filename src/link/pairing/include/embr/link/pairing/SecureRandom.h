/**
 * @file SecureRandom.h
 * @ingroup embr_link_pairing
 * @brief The operating system's cryptographic random number generator.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <span>

namespace embr::link
{

/**
 * @brief Fills buffers from the OS's cryptographically secure generator:
 *        `getentropy()` on macOS and Linux, `BCryptGenRandom()` on Windows
 *        (one source file each, chosen by CMake).
 * @since link_pairing 1.0.0
 */
class SecureRandom
{
  public:
    /**
     * @brief Fills @p out with random bytes.
     * @return False if the OS generator failed (it should not); @p out is
     *         then unspecified and must not be used.
     */
    [[nodiscard]] static bool fill(std::span<uint8_t> out) noexcept;
};

} // namespace embr::link
