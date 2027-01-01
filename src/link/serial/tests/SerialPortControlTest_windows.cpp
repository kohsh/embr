/**
 * @file SerialPortControlTest_windows.cpp
 * @brief Unit tests for Windows serial port control, against a fake Win32 comm
 *        layer.
 */

/* ==== Application Includes ================================================ */
#include "SerialPortControl.h"
#include "SerialPortControlSystem_windows.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>
#include <gtest/gtest.h>

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* ==== Standard Library Includes =========================================== */
#include <set>
#include <vector>

namespace
{

using embr::link::applyPlatformLineSettings;
using embr::link::claimSerialPort;
using embr::link::deassertModemLines;
using embr::link::isIgnorableSerialOptionError;
using embr::link::isSerialPortBusyError;
using embr::link::normalizeSerialPortPath;
using embr::link::releaseSerialPort;
using embr::link::SerialPortControlSystem;

enum class CommCallKind
{
    EscapeCommFunction,
    PurgeComm,
};

struct CommCall
{
    CommCallKind kind;
    HANDLE       handle;
    DWORD        arg;

    bool operator==(const CommCall &) const = default;
};

/**
 * @brief Records EscapeCommFunction and PurgeComm calls and injects failures.
 */
class FakeCommApi
{
  public:
    FakeCommApi()
    {
        sCurrent = this;
    }
    ~FakeCommApi()
    {
        sCurrent = nullptr;
    }

    FakeCommApi(const FakeCommApi &)            = delete;
    FakeCommApi &operator=(const FakeCommApi &) = delete;

    void failEscapeFunc(
        DWORD func
    )
    {
        m_failEscapeFuncs.insert(func);
    }

    void failPurge()
    {
        m_bFailPurge = true;
    }

    [[nodiscard]] const std::vector<CommCall> &calls() const
    {
        return m_calls;
    }

    [[nodiscard]] static SerialPortControlSystem system()
    {
        return {
            .pEscapeCommFunction = &escapeCommFunction,
            .pPurgeComm          = &purgeComm,
        };
    }

  private:
    static BOOL WINAPI escapeCommFunction(
        HANDLE hFile,
        DWORD  dwFunc
    )
    {
        sCurrent->m_calls.push_back(
            {CommCallKind::EscapeCommFunction, hFile, dwFunc}
        );
        return sCurrent->m_failEscapeFuncs.contains(dwFunc) ? FALSE : TRUE;
    }

    static BOOL WINAPI purgeComm(
        HANDLE hFile,
        DWORD  dwFlags
    )
    {
        sCurrent->m_calls.push_back({CommCallKind::PurgeComm, hFile, dwFlags});
        return sCurrent->m_bFailPurge ? FALSE : TRUE;
    }

    inline static FakeCommApi *sCurrent = nullptr;

    std::vector<CommCall> m_calls;
    std::set<DWORD>       m_failEscapeFuncs;
    bool                  m_bFailPurge = false;
};

/**
 * @brief Attaches a harmless overlapped handle (`NUL`) to @p serial so
 *        `is_open()` is true and `native_handle()` is valid without a real COM
 *        port.
 */
HANDLE
openNullHandlePort
(
    asio::serial_port &serial
)
{
    HANDLE handle = ::CreateFileW(
        L"NUL", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED, nullptr
    );
    EXPECT_NE(handle, INVALID_HANDLE_VALUE);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return INVALID_HANDLE_VALUE;
    }

    asio::error_code ec;
    serial.assign(handle, ec);
    if (ec)
    {
        ::CloseHandle(handle);
        ADD_FAILURE() << "serial.assign failed: " << ec.message();
        return INVALID_HANDLE_VALUE;
    }
    EXPECT_TRUE(serial.is_open());
    EXPECT_EQ(serial.native_handle(), handle);
    return handle;
}

} // namespace

TEST(
    SerialPortControlWindowsTest,
    NormalizesComPortPaths
)
{
    EXPECT_EQ(normalizeSerialPortPath("COM1"), "\\\\.\\COM1");
    EXPECT_EQ(normalizeSerialPortPath("COM10"), "\\\\.\\COM10");
    EXPECT_EQ(normalizeSerialPortPath("com42"), "\\\\.\\com42");
    EXPECT_EQ(normalizeSerialPortPath("\\\\.\\COM10"), "\\\\.\\COM10");
    EXPECT_EQ(normalizeSerialPortPath("COM"), "COM");
    EXPECT_EQ(normalizeSerialPortPath("LPT1"), "LPT1");
    EXPECT_EQ(normalizeSerialPortPath("/dev/ttyUSB0"), "/dev/ttyUSB0");
    EXPECT_EQ(normalizeSerialPortPath(""), "");
}

TEST(
    SerialPortControlWindowsTest,
    ClassifiesOptionAndBusyErrors
)
{
    EXPECT_TRUE(isIgnorableSerialOptionError(asio::error_code{}));
    EXPECT_FALSE(isIgnorableSerialOptionError(
        asio::error_code(ERROR_INVALID_PARAMETER, asio::system_category())
    ));

    EXPECT_FALSE(isSerialPortBusyError(asio::error_code{}));
    // What CreateFile reports when another process holds the port.
    EXPECT_TRUE(isSerialPortBusyError(
        asio::error_code(ERROR_ACCESS_DENIED, asio::system_category())
    ));
    EXPECT_TRUE(isSerialPortBusyError(
        asio::error_code(ERROR_SHARING_VIOLATION, asio::system_category())
    ));
    // A port that isn't there is a failure, not a busy port.
    EXPECT_FALSE(isSerialPortBusyError(
        asio::error_code(ERROR_FILE_NOT_FOUND, asio::system_category())
    ));
}

TEST(
    SerialPortControlWindowsTest,
    ClaimsAndReleasesPort
)
{
    asio::io_context  io;
    asio::serial_port serial(io);

    // Closed port: claim returns true, release is a safe no-op.
    EXPECT_TRUE(claimSerialPort(serial));
    releaseSerialPort(serial);
    EXPECT_FALSE(serial.is_open());

    // Open port: claim returns true, release closes the underlying handle.
    const HANDLE handle = openNullHandlePort(serial);
    ASSERT_NE(handle, INVALID_HANDLE_VALUE);
    EXPECT_TRUE(claimSerialPort(serial));
    releaseSerialPort(serial);
    EXPECT_FALSE(serial.is_open());
}

TEST(
    SerialPortControlWindowsTest,
    AppliesPlatformLineSettingsInOrder
)
{
    asio::io_context  io;
    asio::serial_port serial(io);
    const HANDLE      handle = openNullHandlePort(serial);
    ASSERT_NE(handle, INVALID_HANDLE_VALUE);

    FakeCommApi fake;
    applyPlatformLineSettings(serial, FakeCommApi::system());

    const std::vector<CommCall> expected = {
        {CommCallKind::EscapeCommFunction, handle, SETDTR},
        {CommCallKind::EscapeCommFunction, handle, SETRTS},
        {CommCallKind::PurgeComm, handle, PURGE_RXCLEAR},
    };
    EXPECT_EQ(fake.calls(), expected);

    releaseSerialPort(serial);
}

TEST(
    SerialPortControlWindowsTest,
    AppliesPlatformLineSettingsWhenEachApiFails
)
{
    asio::io_context  io;
    asio::serial_port serial(io);
    const HANDLE      handle = openNullHandlePort(serial);
    ASSERT_NE(handle, INVALID_HANDLE_VALUE);

    const std::vector<CommCall> expected = {
        {CommCallKind::EscapeCommFunction, handle, SETDTR},
        {CommCallKind::EscapeCommFunction, handle, SETRTS},
        {CommCallKind::PurgeComm, handle, PURGE_RXCLEAR},
    };

    {
        FakeCommApi fake;
        fake.failEscapeFunc(SETDTR);
        applyPlatformLineSettings(serial, FakeCommApi::system());
        EXPECT_EQ(fake.calls(), expected);
    }
    {
        FakeCommApi fake;
        fake.failEscapeFunc(SETRTS);
        applyPlatformLineSettings(serial, FakeCommApi::system());
        EXPECT_EQ(fake.calls(), expected);
    }
    {
        FakeCommApi fake;
        fake.failPurge();
        applyPlatformLineSettings(serial, FakeCommApi::system());
        EXPECT_EQ(fake.calls(), expected);
    }

    releaseSerialPort(serial);
}

TEST(
    SerialPortControlWindowsTest,
    DeassertsModemLinesOnlyWhenOpen
)
{
    asio::io_context  io;
    asio::serial_port serial(io);

    // Closed port: must not touch EscapeCommFunction.
    {
        FakeCommApi fake;
        deassertModemLines(serial, FakeCommApi::system());
        EXPECT_TRUE(fake.calls().empty());
    }

    const HANDLE handle = openNullHandlePort(serial);
    ASSERT_NE(handle, INVALID_HANDLE_VALUE);

    {
        FakeCommApi fake;
        deassertModemLines(serial, FakeCommApi::system());

        const std::vector<CommCall> expected = {
            {CommCallKind::EscapeCommFunction, handle, CLRDTR},
            {CommCallKind::EscapeCommFunction, handle, CLRRTS},
        };
        EXPECT_EQ(fake.calls(), expected);
    }

    releaseSerialPort(serial);
}

TEST(
    SerialPortControlWindowsTest,
    DeassertsModemLinesWhenEachApiFails
)
{
    asio::io_context  io;
    asio::serial_port serial(io);
    const HANDLE      handle = openNullHandlePort(serial);
    ASSERT_NE(handle, INVALID_HANDLE_VALUE);

    const std::vector<CommCall> expected = {
        {CommCallKind::EscapeCommFunction, handle, CLRDTR},
        {CommCallKind::EscapeCommFunction, handle, CLRRTS},
    };

    {
        FakeCommApi fake;
        fake.failEscapeFunc(CLRDTR);
        deassertModemLines(serial, FakeCommApi::system());
        EXPECT_EQ(fake.calls(), expected);
    }
    {
        FakeCommApi fake;
        fake.failEscapeFunc(CLRRTS);
        deassertModemLines(serial, FakeCommApi::system());
        EXPECT_EQ(fake.calls(), expected);
    }

    releaseSerialPort(serial);
}

TEST(
    SerialPortControlWindowsTest,
    DefaultOverloadsHandleNonComHandlesSafely
)
{
    asio::io_context  io;
    asio::serial_port serial(io);

    deassertModemLines(serial);

    const HANDLE handle = openNullHandlePort(serial);
    ASSERT_NE(handle, INVALID_HANDLE_VALUE);

    applyPlatformLineSettings(serial);
    deassertModemLines(serial);
    releaseSerialPort(serial);
    EXPECT_FALSE(serial.is_open());
}
