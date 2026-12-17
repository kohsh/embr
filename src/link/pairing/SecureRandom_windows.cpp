/**
 * @file SecureRandom_windows.cpp
 * @brief `SecureRandom` on Windows: `BCryptGenRandom()` with the system
 *        preferred generator.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/pairing/SecureRandom.h>

/* ==== System Includes ===================================================== */
// clang-format off
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX // No min() and max() macros over std::numeric_limits.
#endif
#include <windows.h>
#include <bcrypt.h>
// clang-format on

/* ==== Standard Library Includes =========================================== */
#include <limits>

namespace embr::link
{

bool
SecureRandom::fill
(
    std::span<uint8_t> out
) noexcept
{
    if (out.size() > std::numeric_limits<ULONG>::max())
    {
        return false;
    }
    const NTSTATUS status = BCryptGenRandom(
        nullptr, out.data(), static_cast<ULONG>(out.size()),
        BCRYPT_USE_SYSTEM_PREFERRED_RNG
    );
    return BCRYPT_SUCCESS(status);
}

} // namespace embr::link
