/**
 * @file SerialEnumeratorSysfsTest.cpp
 * @brief Unit tests for the Linux sysfs serial port enumerator, against a fake
 *        sysfs directory tree. Runs on every platform.
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumeratorSysfs.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using embr::link::enumerateSysfsSerialPorts;
using embr::link::SerialPortInfo;

namespace fs = std::filesystem;

/**
 * @brief RAII temporary directory holding a fake sysfs tree under `<root>/sys`.
 *
 * Uses real directories rather than symlinks so the tests run without extra
 * privileges on Windows as well as on macOS and Linux. Keeping `sys` one level
 * below the private temporary folder also lets tests place files five parents
 * above `class/tty/<name>/device` without touching the shared temp directory.
 */
class FakeSysfs
{
  public:
    FakeSysfs()
    {
        // ctest runs each test in a process of its own, several at once: a
        // name from the clock and a counter could be another test's, whose
        // tree this would then share (or remove). A directory that this call
        // created is this test's alone.
        std::random_device random;
        const fs::path     temp = fs::temp_directory_path();
        for (int attempt = 0; attempt < 100 && m_root.empty(); ++attempt)
        {
            const uint64_t id = (static_cast<uint64_t>(random()) << 32U) |
                                static_cast<uint64_t>(random());
            const fs::path candidate =
                temp / ("embr_sysfs_test_" + std::to_string(id));
            std::error_code ec;
            if (fs::create_directory(candidate, ec) && !ec)
            {
                m_root = candidate;
            }
        }
        EXPECT_FALSE(m_root.empty()) << "no fresh temporary directory";
    }

    ~FakeSysfs()
    {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }

    FakeSysfs(const FakeSysfs &)            = delete;
    FakeSysfs &operator=(const FakeSysfs &) = delete;

    /** @brief The private temporary directory (one level above `sysfsRoot()`). */
    [[nodiscard]] const fs::path &baseDir() const
    {
        return m_root;
    }

    /** @brief The fake sysfs root passed to `enumerateSysfsSerialPorts()`. */
    [[nodiscard]] fs::path sysfsRoot() const
    {
        return m_root / "sys";
    }

    /** @brief Creates `<sysfs>/class/tty`. */
    [[nodiscard]] fs::path ensureClassTty() const
    {
        const fs::path  ttyRoot = sysfsRoot() / "class" / "tty";
        std::error_code ec;
        fs::create_directories(ttyRoot, ec);
        EXPECT_FALSE(ec) << ec.message();
        return ttyRoot;
    }

    /**
     * @brief Adds `<sysfs>/class/tty/<name>`, with a `device` directory when
     *        @p bHasDevice is true. Returns the `<name>` directory path.
     */
    [[nodiscard]] fs::path addTty(
        std::string_view name,
        bool             bHasDevice = true
    ) const
    {
        const fs::path  ttyDir = ensureClassTty() / name;
        std::error_code ec;
        fs::create_directories(bHasDevice ? (ttyDir / "device") : ttyDir, ec);
        EXPECT_FALSE(ec) << ec.message();
        return ttyDir;
    }

    /** @brief Writes @p content verbatim (binary mode) to @p filePath. */
    static void writeFile(
        const fs::path  &filePath,
        std::string_view content
    )
    {
        std::error_code ec;
        fs::create_directories(filePath.parent_path(), ec);
        EXPECT_FALSE(ec) << ec.message();
        std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(ofs.is_open()) << filePath.string();
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ASSERT_TRUE(ofs.good()) << filePath.string();
    }

  private:
    fs::path m_root;
};

void
sortByPort
(
    std::vector<SerialPortInfo> &ports
)
{
    std::ranges::sort(
        ports, [](const SerialPortInfo &lhs, const SerialPortInfo &rhs)
        { return lhs.port < rhs.port; }
    );
}

// A tty whose `device` entry can't be read (here a symlink to itself, which
// fails with ELOOP) is skipped, and the ports after it are still listed. Its
// name sorts first, so on a file system that lists in name order it comes
// before the good ports.
TEST(
    SerialEnumeratorSysfsTest,
    KeepsListingAfterAnEntryThatCannotBeRead
)
{
    const FakeSysfs fake;
    const fs::path  broken = fake.addTty("tty0broken", false) / "device";
    std::error_code ec;
    fs::create_directory_symlink(broken, broken, ec);
    if (ec)
    {
        GTEST_SKIP() << "can't create a symlink here: " << ec.message();
    }
    (void)fake.addTty("ttyACM0");
    (void)fake.addTty("ttyACM1");

    const std::vector<SerialPortInfo> ports =
        enumerateSysfsSerialPorts(fake.sysfsRoot(), "/dev");

    std::vector<std::string> names;
    names.reserve(ports.size());
    for (const auto &port : ports)
    {
        names.push_back(port.port);
    }
    std::ranges::sort(names);
    EXPECT_EQ(
        names, (std::vector<std::string>{"/dev/ttyACM0", "/dev/ttyACM1"})
    );
}

} // namespace

TEST(
    SerialEnumeratorSysfsTest,
    ReadsAUsbPortsIdentityFromItsParent
)
{
    // Real sysfs has `class/tty/ttyACM0/device` pointing to the USB interface,
    // with the USB device attributes in its parent directory (depth 1).
    const FakeSysfs sysfs;
    const fs::path  ttyDir = sysfs.addTty("ttyACM0");
    FakeSysfs::writeFile(ttyDir / "idVendor", "0483\n");
    FakeSysfs::writeFile(ttyDir / "idProduct", "5740\r\n");
    FakeSysfs::writeFile(ttyDir / "manufacturer", "Example Devices \n");
    FakeSysfs::writeFile(ttyDir / "product", "Example Port\r\n");
    FakeSysfs::writeFile(ttyDir / "serial", "EX-0001  \n");

    const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "/dev/ttyACM0");
    EXPECT_EQ(ports[0].vid, 0x0483U);
    EXPECT_EQ(ports[0].pid, 0x5740U);
    EXPECT_EQ(ports[0].manufacturer, "Example Devices");
    EXPECT_EQ(ports[0].product, "Example Port");
    EXPECT_EQ(ports[0].serialNumber, "EX-0001");
}

TEST(
    SerialEnumeratorSysfsTest,
    ReadsUsbAttributesDirectlyInDeviceFolder
)
{
    const FakeSysfs sysfs;
    const fs::path  deviceDir = sysfs.addTty("ttyUSB0") / "device";
    FakeSysfs::writeFile(deviceDir / "idVendor", "2e8A\n");
    FakeSysfs::writeFile(deviceDir / "idProduct", "000f\n");
    FakeSysfs::writeFile(deviceDir / "manufacturer", "Acme");
    FakeSysfs::writeFile(deviceDir / "product", "Bridge");
    FakeSysfs::writeFile(deviceDir / "serial", "SN-42");

    const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "/dev/ttyUSB0");
    EXPECT_EQ(ports[0].vid, 0x2E8AU);
    EXPECT_EQ(ports[0].pid, 0x000FU);
    EXPECT_EQ(ports[0].manufacturer, "Acme");
    EXPECT_EQ(ports[0].product, "Bridge");
    EXPECT_EQ(ports[0].serialNumber, "SN-42");
}

TEST(
    SerialEnumeratorSysfsTest,
    ListsAPortWithoutUsbParents
)
{
    // Legacy/platform serial ports (such as ttyS0) have a `device` entry but no
    // USB ancestors; the sysfs enumerator lists them with zero VID/PID.
    const FakeSysfs sysfs;
    (void)sysfs.addTty("ttyS0");

    const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "/dev/ttyS0");
    EXPECT_EQ(ports[0].vid, 0U);
    EXPECT_EQ(ports[0].pid, 0U);
    EXPECT_TRUE(ports[0].manufacturer.empty());
    EXPECT_TRUE(ports[0].product.empty());
    EXPECT_TRUE(ports[0].serialNumber.empty());
}

TEST(
    SerialEnumeratorSysfsTest,
    SkipsEntriesWithoutADeviceEntry
)
{
    // Virtual terminals (`tty0`, `console`, `ptmx`) have no `device` entry in
    // `/sys/class/tty/` and are skipped.
    const FakeSysfs sysfs;
    (void)sysfs.addTty("tty0", false);
    (void)sysfs.addTty("console", false);
    (void)sysfs.addTty("ptmx", false);
    (void)sysfs.addTty("ttyACM0", true);

    const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "/dev/ttyACM0");
}

TEST(
    SerialEnumeratorSysfsTest,
    HandlesMissingAndEmptyAttributeFiles
)
{
    const FakeSysfs sysfs;

    // Missing manufacturer, zero-byte product, whitespace-only serial.
    const fs::path partialStrings = sysfs.addTty("ttyACM0");
    FakeSysfs::writeFile(partialStrings / "idVendor", "1234\n");
    FakeSysfs::writeFile(partialStrings / "idProduct", "abcd\n");
    FakeSysfs::writeFile(partialStrings / "product", "");
    FakeSysfs::writeFile(partialStrings / "serial", "   \r\n");

    // Only idVendor present (idProduct missing): treated as non-USB.
    const fs::path vidOnly = sysfs.addTty("ttyACM1");
    FakeSysfs::writeFile(vidOnly / "idVendor", "1234\n");
    FakeSysfs::writeFile(vidOnly / "product", "Ignored");

    // idVendor present, idProduct empty after trimming: treated as non-USB.
    const fs::path emptyPid = sysfs.addTty("ttyACM2");
    FakeSysfs::writeFile(emptyPid / "idVendor", "1234\n");
    FakeSysfs::writeFile(emptyPid / "idProduct", "\r\n");

    // Only idProduct present (idVendor missing): treated as non-USB.
    const fs::path pidOnly = sysfs.addTty("ttyACM3");
    FakeSysfs::writeFile(pidOnly / "idProduct", "abcd\n");

    auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());
    sortByPort(ports);

    ASSERT_EQ(ports.size(), 4U);

    EXPECT_EQ(ports[0].port, "/dev/ttyACM0");
    EXPECT_EQ(ports[0].vid, 0x1234U);
    EXPECT_EQ(ports[0].pid, 0xABCDU);
    EXPECT_TRUE(ports[0].manufacturer.empty());
    EXPECT_TRUE(ports[0].product.empty());
    EXPECT_TRUE(ports[0].serialNumber.empty());

    EXPECT_EQ(ports[1].port, "/dev/ttyACM1");
    EXPECT_EQ(ports[1].vid, 0U);
    EXPECT_EQ(ports[1].pid, 0U);
    EXPECT_TRUE(ports[1].product.empty());

    EXPECT_EQ(ports[2].port, "/dev/ttyACM2");
    EXPECT_EQ(ports[2].vid, 0U);
    EXPECT_EQ(ports[2].pid, 0U);

    EXPECT_EQ(ports[3].port, "/dev/ttyACM3");
    EXPECT_EQ(ports[3].vid, 0U);
    EXPECT_EQ(ports[3].pid, 0U);
}

TEST(
    SerialEnumeratorSysfsTest,
    ClimbsPastPartialIdsToCompleteParent
)
{
    const FakeSysfs sysfs;
    const fs::path  ttyDir    = sysfs.addTty("ttyACM0");
    const fs::path  deviceDir = ttyDir / "device";

    // `device` has only idVendor; its parent has both idVendor and idProduct.
    FakeSysfs::writeFile(deviceDir / "idVendor", "9999\n");
    FakeSysfs::writeFile(ttyDir / "idVendor", "0483\n");
    FakeSysfs::writeFile(ttyDir / "idProduct", "5740\n");
    FakeSysfs::writeFile(ttyDir / "serial", "PARENT-1\n");

    const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].vid, 0x0483U);
    EXPECT_EQ(ports[0].pid, 0x5740U);
    EXPECT_EQ(ports[0].serialNumber, "PARENT-1");
}

TEST(
    SerialEnumeratorSysfsTest,
    StopsClimbingAfterFiveLevels
)
{
    // Depth 0: .../sys/class/tty/ttyACM0/device
    // Depth 1: .../sys/class/tty/ttyACM0
    // Depth 2: .../sys/class/tty
    // Depth 3: .../sys/class
    // Depth 4: .../sys                (reached)
    // Depth 5: <baseDir>              (one too far)
    {
        const FakeSysfs sysfs;
        (void)sysfs.addTty("ttyACM0");
        FakeSysfs::writeFile(sysfs.sysfsRoot() / "idVendor", "0483\n");
        FakeSysfs::writeFile(sysfs.sysfsRoot() / "idProduct", "5740\n");
        FakeSysfs::writeFile(sysfs.sysfsRoot() / "serial", "AT-DEPTH-4\n");

        const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

        ASSERT_EQ(ports.size(), 1U);
        EXPECT_EQ(ports[0].vid, 0x0483U);
        EXPECT_EQ(ports[0].pid, 0x5740U);
        EXPECT_EQ(ports[0].serialNumber, "AT-DEPTH-4");
    }
    {
        const FakeSysfs sysfs;
        (void)sysfs.addTty("ttyACM0");
        FakeSysfs::writeFile(sysfs.baseDir() / "idVendor", "0483\n");
        FakeSysfs::writeFile(sysfs.baseDir() / "idProduct", "5740\n");
        FakeSysfs::writeFile(sysfs.baseDir() / "serial", "AT-DEPTH-5\n");

        const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

        ASSERT_EQ(ports.size(), 1U);
        EXPECT_EQ(ports[0].vid, 0U);
        EXPECT_EQ(ports[0].pid, 0U);
        EXPECT_TRUE(ports[0].serialNumber.empty());
    }
}

TEST(
    SerialEnumeratorSysfsTest,
    KeepsMultiplePortsApart
)
{
    const FakeSysfs sysfs;

    const fs::path acm = sysfs.addTty("ttyACM0");
    FakeSysfs::writeFile(acm / "idVendor", "2e8a\n");
    FakeSysfs::writeFile(acm / "idProduct", "0001\n");
    FakeSysfs::writeFile(acm / "serial", "EX-0001\n");

    const fs::path usb = sysfs.addTty("ttyUSB0");
    FakeSysfs::writeFile(usb / "idVendor", "2e8a\n");
    FakeSysfs::writeFile(usb / "idProduct", "0002\n");
    FakeSysfs::writeFile(usb / "serial", "EX-0002\n");

    (void)sysfs.addTty("ttyS0");
    (void)sysfs.addTty("tty0", false);

    // enumerateSysfsSerialPorts() returns filesystem order; callers that need
    // a deterministic order sort by port (as enumerateSerialPorts() does).
    auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());
    sortByPort(ports);

    ASSERT_EQ(ports.size(), 3U);

    EXPECT_EQ(ports[0].port, "/dev/ttyACM0");
    EXPECT_EQ(ports[0].vid, 0x2E8AU);
    EXPECT_EQ(ports[0].pid, 0x0001U);
    EXPECT_EQ(ports[0].serialNumber, "EX-0001");

    EXPECT_EQ(ports[1].port, "/dev/ttyS0");
    EXPECT_EQ(ports[1].vid, 0U);
    EXPECT_EQ(ports[1].pid, 0U);
    EXPECT_TRUE(ports[1].serialNumber.empty());

    EXPECT_EQ(ports[2].port, "/dev/ttyUSB0");
    EXPECT_EQ(ports[2].vid, 0x2E8AU);
    EXPECT_EQ(ports[2].pid, 0x0002U);
    EXPECT_EQ(ports[2].serialNumber, "EX-0002");
}

TEST(
    SerialEnumeratorSysfsTest,
    ReturnsEmptyWhenClassTtyIsMissingEmptyOrNotADirectory
)
{
    // Missing sysfs root.
    {
        const FakeSysfs sysfs;
        EXPECT_TRUE(
            enumerateSysfsSerialPorts(sysfs.baseDir() / "does-not-exist")
                .empty()
        );
    }
    // Existing sysfs root without class/tty.
    {
        const FakeSysfs sysfs;
        std::error_code ec;
        fs::create_directories(sysfs.sysfsRoot(), ec);
        ASSERT_FALSE(ec);
        EXPECT_TRUE(enumerateSysfsSerialPorts(sysfs.sysfsRoot()).empty());
    }
    // Empty class/tty directory.
    {
        const FakeSysfs sysfs;
        (void)sysfs.ensureClassTty();
        EXPECT_TRUE(enumerateSysfsSerialPorts(sysfs.sysfsRoot()).empty());
    }
    // class/tty is a regular file rather than a directory.
    {
        const FakeSysfs sysfs;
        FakeSysfs::writeFile(sysfs.sysfsRoot() / "class" / "tty", "not a dir");
        EXPECT_TRUE(enumerateSysfsSerialPorts(sysfs.sysfsRoot()).empty());
    }
}

TEST(
    SerialEnumeratorSysfsTest,
    BuildsPortPathUnderGivenDevRoot
)
{
    const FakeSysfs sysfs;
    (void)sysfs.addTty("ttyACM0");

    const auto defaultPorts = enumerateSysfsSerialPorts(sysfs.sysfsRoot());
    ASSERT_EQ(defaultPorts.size(), 1U);
    EXPECT_EQ(defaultPorts[0].port, "/dev/ttyACM0");

    const auto customPorts =
        enumerateSysfsSerialPorts(sysfs.sysfsRoot(), "/custom/dev");
    ASSERT_EQ(customPorts.size(), 1U);
    EXPECT_EQ(customPorts[0].port, "/custom/dev/ttyACM0");
}

TEST(
    SerialEnumeratorSysfsTest,
    ParsesHexEdgeCasesAndReadsFirstLineOnly
)
{
    const FakeSysfs sysfs;

    const fs::path multi = sysfs.addTty("ttyACM0");
    FakeSysfs::writeFile(multi / "idVendor", "12345\nignored\n");
    FakeSysfs::writeFile(multi / "idProduct", "not-hex\n");
    FakeSysfs::writeFile(multi / "product", "First Line \r\nSecond Line\n");

    const auto ports = enumerateSysfsSerialPorts(sysfs.sysfsRoot());

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].vid, 0x2345U);
    EXPECT_EQ(ports[0].pid, 0U);
    EXPECT_EQ(ports[0].product, "First Line");
}
