/**
 * @file HeaderCheckTool.cpp
 * @brief Test helper for `test_boot_tools.py`: evaluates
 *        `embrBootImageHeaderCheck()` on hex-encoded 256-byte headers.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/image/image_header.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace
{

bool
decodeHex256
(
    const std::string                                &hex,
    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> &out
)
{
    if (hex.size() != (static_cast<size_t>(EMBR_BOOT_IMAGE_HEADER_SIZE) * 2U))
    {
        return false;
    }
    for (size_t i = 0U; i < EMBR_BOOT_IMAGE_HEADER_SIZE; ++i)
    {
        unsigned long byteVal = 0UL;
        for (size_t k = 0U; k < 2U; ++k)
        {
            const char c   = hex[(2U * i) + k];
            byteVal      <<= 4U;
            if ((c >= '0') && (c <= '9'))
            {
                byteVal |= static_cast<unsigned long>(c - '0');
            }
            else if ((c >= 'a') && (c <= 'f'))
            {
                byteVal |= static_cast<unsigned long>((c - 'a') + 10);
            }
            else if ((c >= 'A') && (c <= 'F'))
            {
                byteVal |= static_cast<unsigned long>((c - 'A') + 10);
            }
            else
            {
                return false;
            }
        }
        out[i] = static_cast<uint8_t>(byteVal);
    }
    return true;
}

} // namespace

int
main()
{
    try
    {
        std::string line;
        while (std::getline(std::cin, line))
        {
            if (line.empty())
            {
                continue;
            }
            std::istringstream iss(line);
            std::string        hex;
            uint32_t           boardId       = 0U;
            uint32_t           loadAddress   = 0U;
            uint32_t           maxBodySize   = 0U;
            uint16_t           protocolMinor = 0U;
            int                requireMagic  = 0;
            if (!(iss >> hex >> std::hex >> boardId >> loadAddress >>
                  std::dec >> maxBodySize >> protocolMinor >> requireMagic))
            {
                return 2;
            }
            std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> raw{};
            if (!decodeHex256(hex, raw))
            {
                return 2;
            }
            const embrBootImageLimits_t limits = {
                .boardId       = boardId,
                .loadAddress   = loadAddress,
                .maxBodySize   = maxBodySize,
                .protocolMinor = protocolMinor,
            };
            const auto verdict = embrBootImageHeaderCheck(
                raw.data(), &limits, requireMagic != 0
            );
            std::cout << static_cast<int>(verdict) << "\n";
        }
        return 0;
    }
    catch (...)
    {
        return 2;
    }
}
