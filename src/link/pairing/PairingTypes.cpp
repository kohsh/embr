/**
 * @file PairingTypes.cpp
 * @brief `embr::link::PairingCode`'s text form.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/pairing/PairingTypes.h>

namespace embr::link
{

std::string
PairingCode::text() const
{
    constexpr uint32_t kCodeRange = 1000000U;
    std::string        digits     = std::to_string(code % kCodeRange);
    digits.insert(0U, kPairingCodeDigits - digits.size(), '0');
    return digits;
}

} // namespace embr::link
