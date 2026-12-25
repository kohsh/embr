/**
 * @file FuzzedDataProvider.h
 * @brief Deterministic input slicer for libFuzzer and corpus replay builds.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

/**
 * @brief Splits raw fuzzer bytes into typed primitives and byte buffers.
 *
 * Consumes fixed-width scalars from the tail of the buffer and variable-length
 * byte slices from the head, matching standard libFuzzer provider semantics
 * identically across libFuzzer and corpus-replay compilers (Clang, GCC, MSVC).
 */
class FuzzedDataProvider
{
  public:
    FuzzedDataProvider(const uint8_t *pData, size_t size) noexcept
    : m_pData(pData), m_remaining(size)
    {
    }

    FuzzedDataProvider(const FuzzedDataProvider &)            = delete;
    FuzzedDataProvider &operator=(const FuzzedDataProvider &) = delete;

    template <typename T>
    [[nodiscard]] std::vector<T> ConsumeBytes(size_t count)
    {
        static_assert(sizeof(T) == 1U, "ConsumeBytes requires 1-byte type");
        const size_t         take = std::min(count, m_remaining);
        std::vector<T>       out(take);
        if (take > 0U)
        {
            std::memcpy(out.data(), m_pData, take);
            advanceHead(take);
        }
        return out;
    }

    [[nodiscard]] std::string ConsumeBytesAsString(size_t count)
    {
        const size_t take = std::min(count, m_remaining);
        std::string  out;
        if (take > 0U)
        {
            out.assign(reinterpret_cast<const char *>(m_pData), take);
            advanceHead(take);
        }
        return out;
    }

    template <typename T>
    [[nodiscard]] std::vector<T> ConsumeRemainingBytes()
    {
        return ConsumeBytes<T>(m_remaining);
    }

    [[nodiscard]] std::string ConsumeRemainingBytesAsString()
    {
        return ConsumeBytesAsString(m_remaining);
    }

    [[nodiscard]] std::string ConsumeRandomLengthString(size_t maxLength)
    {
        const size_t len =
            ConsumeIntegralInRange<size_t>(0U, std::min(maxLength, m_remaining));
        return ConsumeBytesAsString(len);
    }

    template <typename T>
    [[nodiscard]] T ConsumeIntegral()
    {
        return ConsumeIntegralInRange<T>(
            std::numeric_limits<T>::min(), std::numeric_limits<T>::max()
        );
    }

    template <typename T>
    [[nodiscard]] T ConsumeIntegralInRange(T min, T max)
    {
        static_assert(
            std::is_integral_v<T>, "ConsumeIntegralInRange requires integral T"
        );
        if (min >= max)
        {
            return min;
        }
        const uint64_t range =
            static_cast<uint64_t>(max) - static_cast<uint64_t>(min);
        uint64_t result = 0U;
        size_t   offset = 0U;
        while ((offset < (sizeof(T) * 8U)) && ((range >> offset) > 0U) &&
               (m_remaining > 0U))
        {
            --m_remaining;
            result = (result << 8U) | static_cast<uint64_t>(m_pData[m_remaining]);
            offset += 8U;
        }
        if (range != std::numeric_limits<uint64_t>::max())
        {
            result %= (range + 1U);
        }
        return static_cast<T>(static_cast<uint64_t>(min) + result);
    }

    [[nodiscard]] bool ConsumeBool()
    {
        return (ConsumeIntegral<uint8_t>() & 1U) != 0U;
    }

    template <typename T, size_t N>
    [[nodiscard]] T PickValueInArray(const T (&arr)[N])
    {
        static_assert(N > 0U, "PickValueInArray requires non-empty array");
        return arr[ConsumeIntegralInRange<size_t>(0U, N - 1U)];
    }

    [[nodiscard]] size_t remaining_bytes() const noexcept
    {
        return m_remaining;
    }

  private:
    void advanceHead(size_t count) noexcept
    {
        m_pData     += count;
        m_remaining -= count;
    }

    const uint8_t *m_pData     = nullptr;
    size_t         m_remaining = 0U;
};
