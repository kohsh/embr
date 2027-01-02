/**
 * @file ClientAuthTest.cpp
 * @brief Unit tests for `embr::link_pairing`: SHA-256 and the pairing store.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/pairing/Hex.h>
#include <embr/link/pairing/PairingStore.h>
#include <embr/link/pairing/Sha256.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace
{

using namespace std::chrono_literals;
using embr::link::PairingStore;
using embr::link::Sha256;

/** @brief The pairing file's tag, for the tests. */
constexpr std::string_view kTag = "embr-test-pairing";

/* ==== Static Function Implementations ===================================== */

std::string
hex
(
    const embr::link::Sha256Digest &digest
)
{
    std::string out;
    for (const uint8_t b : digest)
    {
        std::array<char, 3U> buf{};
        (void)std::snprintf(buf.data(), buf.size(), "%02x", b);
        out += buf.data();
    }
    return out;
}

std::string
sha256Hex
(
    std::string_view text
)
{
    return hex(
        Sha256::digest(
            std::span<const uint8_t>(
                reinterpret_cast<const uint8_t *>(text.data()), text.size()
            )
        )
    );
}

/** @brief A clock the test moves by hand. */
struct ManualClock
{
    std::chrono::system_clock::time_point now =
        std::chrono::system_clock::time_point(std::chrono::hours(500000));

    PairingStore::Clock fn()
    {
        return [this]
        {
            return now;
        };
    }
};

/** @brief A file path removed again when the test ends. */
struct TempFile
{
    std::filesystem::path path;

    explicit TempFile(
        const std::string &name
    )
    : path(std::filesystem::temp_directory_path() / name)
    {
        std::filesystem::remove(path);
    }
    ~TempFile()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    TempFile(const TempFile &)            = delete;
    TempFile &operator=(const TempFile &) = delete;
};

/** @brief A code other than @p code. */
uint32_t
otherCode
(
    uint32_t code
)
{
    return (code + 1U) % 1000000U;
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    PairingTest,
    Sha256MatchesNistVectors
)
{
    EXPECT_EQ(
        sha256Hex(""),
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
    );
    EXPECT_EQ(
        sha256Hex("abc"),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    );
    EXPECT_EQ(
        sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
    );
    EXPECT_EQ(
        sha256Hex(std::string(1000000U, 'a')),
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"
    );
}

TEST(
    PairingTest,
    EqualConstantTimeComparesWholeDigest
)
{
    const auto a = Sha256::digest({});
    auto       b = a;
    EXPECT_TRUE(Sha256::equalConstantTime(a, b));
    b.back() ^= 1U;
    EXPECT_FALSE(Sha256::equalConstantTime(a, b));
}

TEST(
    PairingTest,
    ApprovePairsWithoutACode
)
{
    PairingStore store(kTag);
    int          changes = 0;
    store.setChangeCallback([&] { ++changes; });

    const auto pairing = store.approve("Laptop · Chrome");
    ASSERT_TRUE(pairing.has_value());
    EXPECT_EQ(pairing->device.name, "Laptop · Chrome");
    EXPECT_FALSE(store.activeCode().has_value());
    const auto device = store.authenticate(pairing->token);
    ASSERT_TRUE(device.has_value());
    EXPECT_EQ(device->id, pairing->device.id);
    EXPECT_EQ(store.devices().size(), 1U);
    EXPECT_GE(changes, 1);
}

TEST(
    PairingTest,
    PairIssuesTokenThatAuthenticates
)
{
    PairingStore store(kTag);
    int          changes = 0;
    store.setChangeCallback([&] { ++changes; });

    const auto code = store.beginPairing();
    ASSERT_TRUE(code.has_value());
    EXPECT_LT(code->code, 1000000U);
    EXPECT_EQ(code->text().size(), 6U);
    ASSERT_TRUE(store.activeCode().has_value());

    const auto pairing = store.pair(code->code, "Phone \x01 Safari");
    ASSERT_TRUE(pairing.has_value());
    EXPECT_EQ(pairing->device.name, "Phone   Safari")
        << "controls become spaces";
    EXPECT_FALSE(store.activeCode().has_value()) << "a code pairs once";
    EXPECT_FALSE(store.pair(code->code, "Again").has_value());

    const auto device = store.authenticate(pairing->token);
    ASSERT_TRUE(device.has_value());
    EXPECT_EQ(device->id, pairing->device.id);
    ASSERT_EQ(store.devices().size(), 1U);
    EXPECT_GE(changes, 2);

    auto wrong  = pairing->token;
    wrong[0]   ^= 0xFFU;
    EXPECT_FALSE(store.authenticate(wrong).has_value());
    EXPECT_FALSE(store.authenticate(std::span<const uint8_t>()).has_value());

    EXPECT_TRUE(store.revoke(pairing->device.id));
    EXPECT_FALSE(store.revoke(pairing->device.id));
    EXPECT_FALSE(store.authenticate(pairing->token).has_value());
    EXPECT_TRUE(store.devices().empty());
}

TEST(
    PairingTest,
    CodeExpiresAndWrongGuessesCancelIt
)
{
    ManualClock  clock;
    PairingStore store(kTag, {}, clock.fn());

    auto code = store.beginPairing();
    ASSERT_TRUE(code.has_value());
    clock.now += PairingStore::kCodeLifetime + 1s;
    EXPECT_FALSE(store.activeCode().has_value());
    EXPECT_FALSE(store.pair(code->code, "Late").has_value());

    code = store.beginPairing();
    ASSERT_TRUE(code.has_value());
    for (uint32_t i = 0U; i < PairingStore::kMaxCodeAttempts; ++i)
    {
        EXPECT_FALSE(store.pair(otherCode(code->code), "Guess").has_value());
    }
    EXPECT_FALSE(store.activeCode().has_value());
    EXPECT_FALSE(store.pair(code->code, "Right, too late").has_value());

    code = store.beginPairing();
    ASSERT_TRUE(code.has_value());
    store.cancelPairing();
    EXPECT_FALSE(store.pair(code->code, "Cancelled").has_value());
}

TEST(
    PairingTest,
    EmptyNameGetsDefault
)
{
    PairingStore store(kTag);
    const auto   code = store.beginPairing();
    ASSERT_TRUE(code.has_value());
    const auto pairing = store.pair(code->code, "");
    ASSERT_TRUE(pairing.has_value());
    EXPECT_EQ(pairing->device.name, "Unnamed device");
}

TEST(
    PairingTest,
    DevicesPersistAcrossStores
)
{
    const TempFile          file("embr-pairing-test.txt");
    embr::link::AccessToken token{};
    std::string             id;
    {
        PairingStore store(kTag, file.path);
        const auto   code = store.beginPairing();
        ASSERT_TRUE(code.has_value());
        const auto pairing = store.pair(code->code, "Laptop · Firefox");
        ASSERT_TRUE(pairing.has_value());
        token = pairing->token;
        id    = pairing->device.id;
        EXPECT_TRUE(store.lastError().empty()) << store.lastError();
    }
    ASSERT_TRUE(std::filesystem::exists(file.path));

    const PairingStore otherProduct("other-pairing", file.path);
    EXPECT_TRUE(otherProduct.devices().empty())
        << "another product's tag does not read this file";

    PairingStore reloaded(kTag, file.path);
    const auto   devices = reloaded.devices();
    ASSERT_EQ(devices.size(), 1U);
    EXPECT_EQ(devices[0].id, id);
    EXPECT_EQ(devices[0].name, "Laptop · Firefox");
    EXPECT_TRUE(reloaded.authenticate(token).has_value());

    reloaded.revokeAll();
    PairingStore empty(kTag, file.path);
    EXPECT_TRUE(empty.devices().empty());
}

TEST(
    PairingTest,
    LinesWithImpossibleTimesAreSkipped
)
{
    const TempFile file("embr-pairing-times-test.txt");
    {
        const std::string hash(64U, 'a');
        std::ofstream     out(file.path);
        out << kTag << " 1\n"
            << "good\t" << hash
            << "\t1700000000\t1700000001\tGood\n"
            // Past what the system clock can hold.
            << "paired\t" << hash << "\t9223372036854775807\t1\tPaired\n"
            << "seen\t" << hash
            << "\t1\t9223372036854775807\tSeen\n"
            // Before the epoch.
            << "early\t" << hash << "\t-1\t1\tEarly\n"
            << "last\t" << hash << "\t0\t1700000002\tLast\n";
    }
    const PairingStore store(kTag, file.path);
    const auto         devices = store.devices();
    ASSERT_EQ(devices.size(), 2U);
    EXPECT_EQ(devices[0].id, "good");
    EXPECT_EQ(
        devices[0].lastSeen, std::chrono::system_clock::time_point(1700000001s)
    );
    EXPECT_EQ(devices[1].id, "last");
}

TEST(
    PairingTest,
    DamagedLinesAreSkipped
)
{
    const TempFile file("embr-pairing-damaged-test.txt");
    {
        const std::string hash(64U, 'a');
        std::ofstream     out(file.path);
        out << kTag << " 1\n"
            << "\n"
            << "short\t" << hash << "\t1\t1\n"
            << "long\t" << hash << "\t1\t1\tName\tMore\n"
            << "\t" << hash << "\t1\t1\tNo id\n"
            << "hash\t" << std::string(64U, 'x') << "\t1\t1\tBad hash\n"
            << "half\t" << hash.substr(1U) << "\t1\t1\tHalf a digit\n"
            << "time\t" << hash << "\tsoon\t1\tNo time\n"
            << "good\t" << hash << "\t1\t2\tGood\n";
    }
    const PairingStore store(kTag, file.path);
    const auto         devices = store.devices();
    ASSERT_EQ(devices.size(), 1U);
    EXPECT_EQ(devices[0].id, "good");
    EXPECT_TRUE(store.lastError().empty()) << store.lastError();
}

TEST(
    PairingTest,
    LongNamesAreCutBetweenCharacters
)
{
    constexpr size_t  kMax   = embr::link::kMaxDeviceNameLength;
    const std::string accent = "\xC3\xA9"; // two bytes
    PairingStore      store(kTag);

    const auto fits = store.approve(std::string(kMax, 'n'));
    ASSERT_TRUE(fits.has_value());
    EXPECT_EQ(fits->device.name, std::string(kMax, 'n'));

    const std::string start(kMax - 1U, 'n');
    const auto        cut = store.approve(start + accent);
    ASSERT_TRUE(cut.has_value());
    EXPECT_EQ(cut->device.name, start) << "no half of a character";
}

TEST(
    PairingTest,
    AFileThatCannotBeWrittenIsReported
)
{
    const TempFile blocker("embr-pairing-blocker-test.txt");
    std::ofstream(blocker.path) << "a file, not a folder\n";

    PairingStore store(kTag, blocker.path / "devices.txt");
    const auto   pairing = store.approve("Laptop");
    ASSERT_TRUE(pairing.has_value());
    EXPECT_FALSE(store.lastError().empty());
    EXPECT_TRUE(store.authenticate(pairing->token).has_value())
        << "paired all the same, until the program ends";
}

TEST(
    PairingTest,
    KeepsAnUnreadableFileIfAsked
)
{
    const TempFile    file("embr_pairing_unreadable.txt");
    const TempFile    kept("embr_pairing_unreadable.txt.unreadable");
    const std::string header = std::string(kTag) + " 1\n";
    const auto        read   = [](const std::filesystem::path &path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };

    for (const std::string &text : {
             std::string("another-tag 1\n"),
             header + "damaged\n",
             header + "id\t" + std::string(64U, 'a') + "\t-1\t0\tname\n",
             header + "id\t" + std::string(64U, 'a') + "\tx\t0\tname\n",
         })
    {
        for (const bool bKeep : {false, true})
        {
            std::filesystem::remove(kept.path);
            std::ofstream(file.path, std::ios::binary) << text;
            PairingStore store(kTag, file.path);
            store.setKeepUnreadable(bKeep);
            EXPECT_EQ(read(file.path), text) << "nothing is saved yet";
            ASSERT_TRUE(store.approve("Phone").has_value());
            EXPECT_EQ(store.lastError(), "");
            EXPECT_EQ(read(kept.path), bKeep ? text : "") << text;
            EXPECT_EQ(PairingStore(kTag, file.path).devices().size(), 1U);

            // Only the unreadable one is kept, not those that follow it.
            ASSERT_TRUE(store.approve("Tablet").has_value());
            EXPECT_EQ(read(kept.path), bKeep ? text : "") << text;
        }
    }

    // A file that could be read is replaced as ever.
    std::filesystem::remove(kept.path);
    PairingStore store(kTag, file.path);
    store.setKeepUnreadable(true);
    ASSERT_TRUE(store.approve("Laptop").has_value());
    EXPECT_FALSE(std::filesystem::exists(kept.path));
}

TEST(
    PairingTest,
    LeavesAnUnreadableFileThatCannotBeKept
)
{
    const TempFile file("embr_pairing_not_kept.txt");
    const TempFile kept("embr_pairing_not_kept.txt.unreadable");
    const auto     inside = kept.path / "x";
    std::ofstream(file.path) << "another-tag 1\n";
    // A folder that isn't empty is in the way.
    std::filesystem::create_directories(inside);

    PairingStore store(kTag, file.path);
    store.setKeepUnreadable(true);
    EXPECT_TRUE(store.approve("Phone").has_value());
    EXPECT_NE(store.lastError().find(kept.path.string()), std::string::npos)
        << store.lastError();
    EXPECT_EQ(store.devices().size(), 1U) << "still paired in memory";
    std::string word;
    std::ifstream(file.path) >> word;
    EXPECT_EQ(word, "another-tag");

    std::filesystem::remove(inside);
    std::filesystem::remove(kept.path);
    EXPECT_TRUE(store.approve("Tablet").has_value());
    EXPECT_EQ(store.lastError(), "");
    EXPECT_EQ(PairingStore(kTag, file.path).devices().size(), 2U);
}

TEST(
    PairingTest,
    SetFileSwitchesToItsDevices
)
{
    const TempFile first("embr-pairing-first-test.txt");
    const TempFile second("embr-pairing-second-test.txt");
    PairingStore   store(kTag, first.path);
    ASSERT_TRUE(store.approve("One").has_value());

    int changes = 0;
    store.setChangeCallback([&] { ++changes; });
    store.setFile(first.path);
    EXPECT_EQ(changes, 0) << "the same file is no change";
    EXPECT_EQ(store.devices().size(), 1U);

    store.setFile(second.path);
    EXPECT_EQ(changes, 1);
    EXPECT_TRUE(store.devices().empty());

    // Nothing to forget, nothing to report.
    store.revokeAll();
    store.cancelPairing();
    EXPECT_EQ(changes, 1);

    store.setFile(first.path);
    ASSERT_EQ(store.devices().size(), 1U);
    EXPECT_EQ(store.devices()[0].name, "One");
}

TEST(
    PairingTest,
    HexReadsEitherCaseAndNothingElse
)
{
    using embr::link::Hex;
    std::array<uint8_t, 3U> out{};
    EXPECT_TRUE(Hex::decode("09afAF", out));
    EXPECT_EQ(out, (std::array<uint8_t, 3U>{0x09U, 0xAFU, 0xAFU}));
    EXPECT_EQ(Hex::encode(out), "09afaf");
    // Just outside each range of digits, in either half of a byte.
    for (const char c : std::string_view("/:@G`g "))
    {
        EXPECT_FALSE(Hex::decode(std::string("00000") + c, out)) << c;
        EXPECT_FALSE(Hex::decode(std::string("0000") + c + "0", out)) << c;
    }
    EXPECT_FALSE(Hex::decode("09af", out));
    EXPECT_FALSE(Hex::decode("09afaf00", out));
}

TEST(
    PairingTest,
    DeviceCapDropsLeastRecentlySeen
)
{
    ManualClock  clock;
    PairingStore store(kTag, {}, clock.fn());

    std::optional<embr::link::Pairing> first;
    for (size_t i = 0U; i <= PairingStore::kMaxDevices; ++i)
    {
        clock.now       += 1s;
        const auto code  = store.beginPairing();
        ASSERT_TRUE(code.has_value());
        const auto pairing = store.pair(code->code, "Device");
        ASSERT_TRUE(pairing.has_value());
        if (i == 0U)
        {
            first = pairing;
        }
    }
    EXPECT_EQ(store.devices().size(), PairingStore::kMaxDevices);
    ASSERT_TRUE(first.has_value());
    EXPECT_FALSE(store.authenticate(first->token).has_value());
}
