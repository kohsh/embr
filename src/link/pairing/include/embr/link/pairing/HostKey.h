/**
 * @file HostKey.h
 * @ingroup embr_link_pairing
 * @brief The host's long-term key for the secure channel, kept in a file.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace embr::link
{

/**
 * @brief The host's long-term X25519 key: the one network clients pin.
 *
 * Loaded from its file, or made (from the OS random generator) and saved
 * there, readable only by the user, the first time. Without a file it lives
 * only as long as the object. Immutable once made, so shared freely.
 * @since link_pairing 1.0.0
 */
class HostKey
{
  public:
    /** @brief A key's bytes. */
    using Bytes = std::array<uint8_t, 32>;

    /**
     * @brief Loads the key from @p file, or makes and saves one.
     * @param file Where it is kept; empty: a key for this run only.
     * @param fileTag The product's name for the file, the first word of its
     *        line (e.g. `"acme-host-key"`); a file with another tag holds
     *        no key.
     * @param error Set to why, when the result is null, or when the key
     *        could not be saved (it still works for this run).
     * @return Null if the random generator failed, or the file exists but
     *         holds no key (it is never overwritten).
     */
    [[nodiscard]] static std::shared_ptr<const HostKey> loadOrCreate(
        const std::filesystem::path &file,
        std::string_view             fileTag,
        std::string                 &error
    );

    /** @brief A key from known secret bytes (tests). */
    [[nodiscard]] static std::shared_ptr<const HostKey>
    fromSecret(const Bytes &secret);

    ~HostKey();
    HostKey(const HostKey &)            = delete;
    HostKey &operator=(const HostKey &) = delete;

    /** @brief The secret half (only the secure channel needs it). */
    [[nodiscard]] const Bytes &secret() const noexcept;
    /** @brief The public half, sent to every client. */
    [[nodiscard]] const Bytes &publicKey() const noexcept;
    /**
     * @brief The public key's fingerprint in hex (32 digits): what pairing
     *        links carry and people compare.
     */
    [[nodiscard]] const std::string &fingerprint() const noexcept;

  private:
    explicit HostKey(const Bytes &secret);

    Bytes       m_secret{};
    Bytes       m_public{};
    std::string m_fingerprint;
};

} // namespace embr::link
