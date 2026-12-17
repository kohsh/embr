/**
 * @file HostKey.cpp
 * @ingroup embr_link_pairing
 * @brief The host's long-term key and its file.
 *
 * The file is one line, `<tag> 1 <secret, hex>` (the product's tag and the
 * format's version), written beside
 * itself and renamed into place, readable only by the user.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/channel/channel.h>
#include <embr/link/pairing/Hex.h>
#include <embr/link/pairing/HostKey.h>
#include <embr/link/pairing/SecureRandom.h>

/* ==== Standard Library Includes =========================================== */
#include <fstream>
#include <system_error>

namespace embr::link
{

namespace
{

constexpr std::string_view kFileVersion = " 1";

/** @brief Writes @p secret to @p file (atomically, user-only). */
bool
save
(
    const std::filesystem::path &file,
    std::string_view             header,
    const HostKey::Bytes        &secret,
    std::string                 &error
)
{
    std::error_code ec;
    if (file.has_parent_path())
    {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    auto temp  = file;
    temp      += ".tmp";
    {
        std::ofstream out(temp, std::ios::trunc);
        if (!out)
        {
            error = "could not write " + temp.string();
            return false;
        }
        std::filesystem::permissions(
            temp,
            std::filesystem::perms::owner_read |
                std::filesystem::perms::owner_write,
            ec
        );
        out << header << ' ' << Hex::encode(secret) << '\n';
        if (!out.flush())
        {
            error = "could not write " + temp.string();
            return false;
        }
    }
    std::filesystem::rename(temp, file, ec);
    if (ec)
    {
        error = "could not replace " + file.string() + ": " + ec.message();
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

} // namespace

/* ==== Public Function Implementations ===================================== */

std::shared_ptr<const HostKey>
HostKey::loadOrCreate
(
    const std::filesystem::path &file,
    std::string_view             fileTag,
    std::string                 &error
)
{
    const std::string header = std::string(fileTag) + std::string(kFileVersion);
    Bytes             secret{};
    std::error_code   ec;
    if (!file.empty() && std::filesystem::exists(file, ec))
    {
        std::ifstream in(file);
        std::string   line;
        std::getline(in, line);
        const std::string prefix = header + " ";
        if (!line.starts_with(prefix) ||
            !Hex::decode(std::string_view(line).substr(prefix.size()), secret))
        {
            error = file.string() + " holds no host key";
            return nullptr;
        }
        return fromSecret(secret);
    }
    if (!SecureRandom::fill(secret))
    {
        error = "the random generator failed";
        return nullptr;
    }
    if (!file.empty() && !save(file, header, secret, error))
    {
        // Still usable for this run; clients will see a new key next time.
        error = "host key not saved: " + error;
    }
    return fromSecret(secret);
}

std::shared_ptr<const HostKey>
HostKey::fromSecret
(
    const Bytes &secret
)
{
    return std::shared_ptr<const HostKey>(new HostKey(secret));
}

HostKey::HostKey
(
    const Bytes &secret
)
: m_secret(secret)
{
    embrLinkChannelPublicKey(m_secret.data(), m_public.data());
    std::array<uint8_t, EMBR_LINK_CHANNEL_FINGERPRINT_SIZE> print{};
    embrLinkChannelFingerprint(m_public.data(), print.data());
    m_fingerprint = Hex::encode(print);
}

HostKey::~HostKey()
{
    volatile uint8_t *pByte = m_secret.data();
    for (size_t i = 0U; i < m_secret.size(); ++i)
    {
        pByte[i] = 0U;
    }
}

const HostKey::Bytes &
HostKey::secret() const noexcept
{
    return m_secret;
}

const HostKey::Bytes &
HostKey::publicKey() const noexcept
{
    return m_public;
}

const std::string &
HostKey::fingerprint() const noexcept
{
    return m_fingerprint;
}

} // namespace embr::link
