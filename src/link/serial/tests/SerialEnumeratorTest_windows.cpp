/**
 * @file SerialEnumeratorTest_windows.cpp
 * @brief Unit tests for the Windows serial port enumerator, against a fake
 *        SetupAPI and Registry layer.
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumerator.h"
#include "SerialEnumeratorSystem_windows.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <setupapi.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{

using embr::link::enumeratePlatformSerialPorts;
using embr::link::SerialEnumeratorSystem;
using embr::link::SerialPortInfo;

// GUID_DEVINTERFACE_COMPORT = {86E0D1E0-8089-11D0-9CE4-08003E301F73}
constexpr GUID kExpectedComPortGuid = {
    0x86E0D1E0U,
    0x8089U,
    0x11D0U,
    {0x9CU, 0xE4U, 0x08U, 0x00U, 0x3EU, 0x30U, 0x1FU, 0x73U}};

// DEVPKEY_Device_BusReportedDeviceDesc =
// {540b947e-8b40-45bc-a8a2-6a0b894cbda2}, 4
constexpr DEVPROPKEY kExpectedBusDescKey = {
    {0x540b947eU,
     0x8b40U,
     0x45bcU,
     {0xa8U, 0xa2U, 0x6aU, 0x0bU, 0x89U, 0x4cU, 0xbdU, 0xa2U}},
    4U};

struct FakeDevice
{
    bool                        bOpenRegKeyFails = false;
    LONG                        regQueryStatus   = ERROR_SUCCESS;
    DWORD                       portNameType     = REG_SZ;
    std::optional<std::wstring> portName;
    bool bPortNameUnterminated = false; ///< No NUL, as the registry allows
    bool bInstanceIdFails      = false;
    std::optional<std::wstring>   instanceId;
    std::map<DWORD, std::wstring> registryProps;
    std::set<DWORD>               failRegistryPropDataCall;
    std::optional<std::wstring>   busReportedDesc;
    bool                          bFailBusDescDataCall = false;
    bool                          bBusDescTooSmall     = false;
};

/**
 * @brief An in-memory SetupAPI / Registry fake behind a SerialEnumeratorSystem.
 *
 * Tracks every opened HDEVINFO and HKEY against its close/destroy call so
 * tests catch handle leaks on every success and failure path.
 */
class FakeSetupApi
{
  public:
    FakeSetupApi()
    {
        sCurrent = this;
    }
    ~FakeSetupApi()
    {
        sCurrent = nullptr;
    }

    FakeSetupApi(const FakeSetupApi &)            = delete;
    FakeSetupApi &operator=(const FakeSetupApi &) = delete;

    void addDevice(
        FakeDevice device
    )
    {
        m_devices.push_back(std::move(device));
    }

    void failGetClassDevs()
    {
        m_bGetClassDevsFails = true;
    }

    [[nodiscard]] int openDevInfos() const
    {
        return m_openDevInfos;
    }

    [[nodiscard]] int openRegKeys() const
    {
        return m_openRegKeys;
    }

    [[nodiscard]] static SerialEnumeratorSystem system()
    {
        return {
            .pSetupDiGetClassDevsW              = &getClassDevsW,
            .pSetupDiEnumDeviceInfo             = &enumDeviceInfo,
            .pSetupDiOpenDevRegKey              = &openDevRegKey,
            .pRegQueryValueExW                  = &regQueryValueExW,
            .pRegCloseKey                       = &regCloseKey,
            .pSetupDiGetDeviceInstanceIdW       = &getDeviceInstanceIdW,
            .pSetupDiGetDeviceRegistryPropertyW = &getDeviceRegistryPropertyW,
            .pSetupDiGetDevicePropertyW         = &getDevicePropertyW,
            .pSetupDiDestroyDeviceInfoList      = &destroyDeviceInfoList,
        };
    }

  private:
    static HDEVINFO fakeDevInfoHandle()
    {
        return reinterpret_cast<HDEVINFO>(static_cast<uintptr_t>(0x1000U));
    }

    static HKEY fakeRegKeyHandle(
        uintptr_t id
    )
    {
        return reinterpret_cast<HKEY>(static_cast<uintptr_t>(0x2000U + id));
    }

    static const FakeDevice *deviceFor(
        PSP_DEVINFO_DATA pDevData
    )
    {
        if (pDevData == nullptr || pDevData->DevInst == 0U ||
            pDevData->DevInst > sCurrent->m_devices.size())
        {
            return nullptr;
        }
        return &sCurrent->m_devices[pDevData->DevInst - 1U];
    }

    static HDEVINFO WINAPI getClassDevsW(
        const GUID *pClassGuid,
        PCWSTR /*pEnumerator*/,
        HWND /*hwndParent*/,
        DWORD flags
    )
    {
        EXPECT_NE(pClassGuid, nullptr);
        if (pClassGuid != nullptr)
        {
            EXPECT_EQ(
                std::memcmp(pClassGuid, &kExpectedComPortGuid, sizeof(GUID)), 0
            );
        }
        EXPECT_EQ(flags, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);

        if (sCurrent->m_bGetClassDevsFails)
        {
            return INVALID_HANDLE_VALUE;
        }
        ++sCurrent->m_openDevInfos;
        return fakeDevInfoHandle();
    }

    static BOOL WINAPI enumDeviceInfo(
        HDEVINFO         devInfo,
        DWORD            memberIndex,
        PSP_DEVINFO_DATA pDevData
    )
    {
        EXPECT_EQ(devInfo, fakeDevInfoHandle());
        EXPECT_NE(pDevData, nullptr);
        if (pDevData == nullptr)
        {
            return FALSE;
        }
        EXPECT_EQ(pDevData->cbSize, sizeof(SP_DEVINFO_DATA));
        if (memberIndex >= sCurrent->m_devices.size())
        {
            return FALSE;
        }
        pDevData->DevInst = memberIndex + 1U;
        return TRUE;
    }

    static HKEY WINAPI openDevRegKey(
        HDEVINFO         devInfo,
        PSP_DEVINFO_DATA pDevData,
        DWORD            scope,
        DWORD            hwProfile,
        DWORD            keyType,
        REGSAM           samDesired
    )
    {
        EXPECT_EQ(devInfo, fakeDevInfoHandle());
        EXPECT_EQ(scope, DICS_FLAG_GLOBAL);
        EXPECT_EQ(hwProfile, 0U);
        EXPECT_EQ(keyType, DIREG_DEV);
        EXPECT_EQ(samDesired, static_cast<REGSAM>(KEY_READ));

        const FakeDevice *pDev = deviceFor(pDevData);
        if (pDev == nullptr || pDev->bOpenRegKeyFails)
        {
            return reinterpret_cast<HKEY>(INVALID_HANDLE_VALUE);
        }
        const HKEY key            = fakeRegKeyHandle(++sCurrent->m_nextKeyId);
        sCurrent->m_openKeys[key] = pDevData->DevInst - 1U;
        ++sCurrent->m_openRegKeys;
        return key;
    }

    static LSTATUS WINAPI regQueryValueExW(
        HKEY    hKey,
        LPCWSTR pValueName,
        LPDWORD /*pReserved*/,
        LPDWORD pType,
        LPBYTE  pData,
        LPDWORD pCbData
    )
    {
        EXPECT_STREQ(pValueName, L"PortName");
        const auto it = sCurrent->m_openKeys.find(hKey);
        EXPECT_NE(it, sCurrent->m_openKeys.end());
        if (it == sCurrent->m_openKeys.end())
        {
            return ERROR_INVALID_HANDLE;
        }

        const FakeDevice &dev = sCurrent->m_devices[it->second];
        if (dev.regQueryStatus != ERROR_SUCCESS)
        {
            return dev.regQueryStatus;
        }
        if (!dev.portName.has_value())
        {
            return ERROR_FILE_NOT_FOUND;
        }

        if (pType != nullptr)
        {
            *pType = dev.portNameType;
        }

        if (dev.portNameType != REG_SZ && dev.portNameType != REG_EXPAND_SZ)
        {
            if (pCbData != nullptr)
            {
                *pCbData = sizeof(DWORD);
            }
            return ERROR_SUCCESS;
        }

        const size_t bytesNeeded =
            (dev.portName->size() + (dev.bPortNameUnterminated ? 0U : 1U)) *
            sizeof(wchar_t);
        if (pCbData == nullptr || pData == nullptr || *pCbData < bytesNeeded)
        {
            if (pCbData != nullptr)
            {
                *pCbData = static_cast<DWORD>(bytesNeeded);
            }
            return ERROR_MORE_DATA;
        }

        std::memcpy(pData, dev.portName->c_str(), bytesNeeded);
        *pCbData = static_cast<DWORD>(bytesNeeded);
        return ERROR_SUCCESS;
    }

    static LSTATUS WINAPI regCloseKey(
        HKEY hKey
    )
    {
        const auto it = sCurrent->m_openKeys.find(hKey);
        EXPECT_NE(it, sCurrent->m_openKeys.end());
        if (it != sCurrent->m_openKeys.end())
        {
            sCurrent->m_openKeys.erase(it);
        }
        --sCurrent->m_openRegKeys;
        return ERROR_SUCCESS;
    }

    static BOOL WINAPI getDeviceInstanceIdW(
        HDEVINFO         devInfo,
        PSP_DEVINFO_DATA pDevData,
        PWSTR            pDeviceInstanceId,
        DWORD            deviceInstanceIdSize,
        PDWORD           pRequiredSize
    )
    {
        EXPECT_EQ(devInfo, fakeDevInfoHandle());
        const FakeDevice *pDev = deviceFor(pDevData);
        if (pDev == nullptr || pDev->bInstanceIdFails ||
            !pDev->instanceId.has_value())
        {
            return FALSE;
        }

        const DWORD neededChars =
            static_cast<DWORD>(pDev->instanceId->size() + 1U);
        if (pRequiredSize != nullptr)
        {
            *pRequiredSize = neededChars;
        }
        if (pDeviceInstanceId == nullptr || deviceInstanceIdSize < neededChars)
        {
            return FALSE;
        }
        std::memcpy(
            pDeviceInstanceId, pDev->instanceId->c_str(),
            neededChars * sizeof(wchar_t)
        );
        return TRUE;
    }

    static BOOL WINAPI getDeviceRegistryPropertyW(
        HDEVINFO         devInfo,
        PSP_DEVINFO_DATA pDevData,
        DWORD            property,
        PDWORD           pPropertyRegDataType,
        PBYTE            pPropertyBuffer,
        DWORD            propertyBufferSize,
        PDWORD           pRequiredSize
    )
    {
        EXPECT_EQ(devInfo, fakeDevInfoHandle());
        const FakeDevice *pDev = deviceFor(pDevData);
        if (pDev == nullptr)
        {
            return FALSE;
        }
        const auto it = pDev->registryProps.find(property);
        if (it == pDev->registryProps.end())
        {
            if (pRequiredSize != nullptr)
            {
                *pRequiredSize = 0U;
            }
            return FALSE;
        }

        const DWORD bytesNeeded =
            static_cast<DWORD>((it->second.size() + 1U) * sizeof(wchar_t));
        if (pPropertyRegDataType != nullptr)
        {
            *pPropertyRegDataType = REG_SZ;
        }
        if (pRequiredSize != nullptr)
        {
            *pRequiredSize = bytesNeeded;
        }
        if (pPropertyBuffer == nullptr)
        {
            return FALSE;
        }
        if (pDev->failRegistryPropDataCall.contains(property) ||
            propertyBufferSize < bytesNeeded)
        {
            return FALSE;
        }
        std::memcpy(pPropertyBuffer, it->second.c_str(), bytesNeeded);
        return TRUE;
    }

    static BOOL WINAPI getDevicePropertyW(
        HDEVINFO          devInfo,
        PSP_DEVINFO_DATA  pDevData,
        const DEVPROPKEY *pPropertyKey,
        DEVPROPTYPE      *pPropertyType,
        PBYTE             pPropertyBuffer,
        DWORD             propertyBufferSize,
        PDWORD            pRequiredSize,
        DWORD             flags
    )
    {
        EXPECT_EQ(devInfo, fakeDevInfoHandle());
        EXPECT_NE(pPropertyKey, nullptr);
        if (pPropertyKey != nullptr)
        {
            EXPECT_EQ(
                std::memcmp(
                    pPropertyKey, &kExpectedBusDescKey, sizeof(DEVPROPKEY)
                ),
                0
            );
        }
        EXPECT_EQ(flags, 0U);

        const FakeDevice *pDev = deviceFor(pDevData);
        if (pDev == nullptr)
        {
            return FALSE;
        }
        if (pDev->bBusDescTooSmall)
        {
            if (pRequiredSize != nullptr)
            {
                *pRequiredSize = 1U;
            }
            return FALSE;
        }
        if (!pDev->busReportedDesc.has_value())
        {
            if (pRequiredSize != nullptr)
            {
                *pRequiredSize = 0U;
            }
            return FALSE;
        }

        const DWORD bytesNeeded = static_cast<DWORD>(
            (pDev->busReportedDesc->size() + 1U) * sizeof(wchar_t)
        );
        if (pPropertyType != nullptr)
        {
            *pPropertyType = DEVPROP_TYPE_STRING;
        }
        if (pRequiredSize != nullptr)
        {
            *pRequiredSize = bytesNeeded;
        }
        if (pPropertyBuffer == nullptr)
        {
            return FALSE;
        }
        if (pDev->bFailBusDescDataCall || propertyBufferSize < bytesNeeded)
        {
            return FALSE;
        }
        std::memcpy(
            pPropertyBuffer, pDev->busReportedDesc->c_str(), bytesNeeded
        );
        return TRUE;
    }

    static BOOL WINAPI destroyDeviceInfoList(
        HDEVINFO devInfo
    )
    {
        EXPECT_EQ(devInfo, fakeDevInfoHandle());
        --sCurrent->m_openDevInfos;
        return TRUE;
    }

    inline static FakeSetupApi *sCurrent = nullptr;

    std::vector<FakeDevice> m_devices;
    std::map<HKEY, size_t>  m_openKeys;
    uintptr_t               m_nextKeyId          = 0U;
    int                     m_openDevInfos       = 0;
    int                     m_openRegKeys        = 0;
    bool                    m_bGetClassDevsFails = false;
};

/** @brief Enumerates @p fake and verifies no HDEVINFO or HKEY leaked. */
std::vector<SerialPortInfo>
enumerate
(
    const FakeSetupApi &fake
)
{
    std::vector<SerialPortInfo> ports =
        enumeratePlatformSerialPorts(FakeSetupApi::system());
    EXPECT_EQ(fake.openDevInfos(), 0);
    EXPECT_EQ(fake.openRegKeys(), 0);
    return ports;
}

} // namespace

TEST(
    SerialEnumeratorWindowsTest,
    ReadsMultipleUsbPortsWithFullIdentity
)
{
    FakeSetupApi fake;
    fake.addDevice(
        {
            .portName        = L"COM3",
            .instanceId      = L"USB\\VID_0483&PID_5740\\EX-0001",
            .registryProps   = {{SPDRP_MFG, L"Example Devices"},
                                {SPDRP_FRIENDLYNAME, L"USB Serial (COM3)"}},
            .busReportedDesc = L"Example CDC Port",
        }
    );
    fake.addDevice(
        {
            .portName        = L"COM12",
            .instanceId      = L"usb\\vid_2e8a&pid_0a1f\\SER-002",
            .registryProps   = {{SPDRP_MFG, L"Other Vendor"},
                                {SPDRP_DEVICEDESC, L"Fallback Desc"}},
            .busReportedDesc = L"Secondary Port",
        }
    );

    const auto ports = enumerate(fake);

    ASSERT_EQ(ports.size(), 2U);
    EXPECT_EQ(ports[0].port, "COM3");
    EXPECT_EQ(ports[0].vid, 0x0483U);
    EXPECT_EQ(ports[0].pid, 0x5740U);
    EXPECT_EQ(ports[0].manufacturer, "Example Devices");
    EXPECT_EQ(ports[0].product, "Example CDC Port");
    EXPECT_EQ(ports[0].serialNumber, "EX-0001");

    EXPECT_EQ(ports[1].port, "COM12");
    EXPECT_EQ(ports[1].vid, 0x2E8AU);
    EXPECT_EQ(ports[1].pid, 0x0A1FU);
    EXPECT_EQ(ports[1].manufacturer, "Other Vendor");
    EXPECT_EQ(ports[1].product, "Secondary Port");
    EXPECT_EQ(ports[1].serialNumber, "SER-002");
}

TEST(
    SerialEnumeratorWindowsTest,
    ListsPortsWithoutUsbIdentifiersAndFallsBackForDescription
)
{
    FakeSetupApi fake;
    // Falls back to SPDRP_FRIENDLYNAME when BusReportedDeviceDesc is absent.
    fake.addDevice(
        {
            .portNameType  = REG_EXPAND_SZ,
            .portName      = L"COM1",
            .instanceId    = L"ACPI\\PNP0501\\1",
            .registryProps = {{SPDRP_MFG, L"(Standard port types)"},
                              {SPDRP_FRIENDLYNAME,
                               L"Communications Port (COM1)"}},
        }
    );
    // Falls back to SPDRP_DEVICEDESC when both BusReportedDeviceDesc and
    // SPDRP_FRIENDLYNAME are absent.
    fake.addDevice(
        {
            .portName      = L"COM2",
            .instanceId    = L"ROOT\\PORTS\\0000",
            .registryProps = {{SPDRP_DEVICEDESC, L"Virtual Serial Port"}},
        }
    );

    const auto ports = enumerate(fake);

    ASSERT_EQ(ports.size(), 2U);
    EXPECT_EQ(ports[0].port, "COM1");
    EXPECT_EQ(ports[0].vid, 0U);
    EXPECT_EQ(ports[0].pid, 0U);
    EXPECT_EQ(ports[0].manufacturer, "(Standard port types)");
    EXPECT_EQ(ports[0].product, "Communications Port (COM1)");
    EXPECT_EQ(ports[0].serialNumber, "1");

    EXPECT_EQ(ports[1].port, "COM2");
    EXPECT_EQ(ports[1].vid, 0U);
    EXPECT_EQ(ports[1].pid, 0U);
    EXPECT_TRUE(ports[1].manufacturer.empty());
    EXPECT_EQ(ports[1].product, "Virtual Serial Port");
    EXPECT_EQ(ports[1].serialNumber, "0000");
}

TEST(
    SerialEnumeratorWindowsTest,
    HandlesCompositeAndMalformedInstanceIds
)
{
    FakeSetupApi fake;
    // Composite interface instance IDs contain '&' in the tail; serialNumber is
    // left empty rather than storing the Windows-generated suffix.
    fake.addDevice(
        {
            .portName   = L"COM4",
            .instanceId = L"USB\\VID_0483&PID_5740&MI_00\\6&12345678&0&0000",
        }
    );
    // Non-hex character in VID fails VID parsing while PID and serial succeed.
    fake.addDevice(
        {
            .portName   = L"COM5",
            .instanceId = L"USB\\VID_12G4&PID_ABCD\\CLEAN99",
        }
    );
    // Truncated tag and no backslash.
    fake.addDevice(
        {
            .portName   = L"COM6",
            .instanceId = L"VID_12",
        }
    );
    // Trailing backslash yields no serial tail.
    fake.addDevice(
        {
            .portName   = L"COM7",
            .instanceId = L"USB\\VID_0483&PID_5740\\",
        }
    );

    const auto ports = enumerate(fake);

    ASSERT_EQ(ports.size(), 4U);
    EXPECT_EQ(ports[0].vid, 0x0483U);
    EXPECT_EQ(ports[0].pid, 0x5740U);
    EXPECT_TRUE(ports[0].serialNumber.empty());

    EXPECT_EQ(ports[1].vid, 0U);
    EXPECT_EQ(ports[1].pid, 0xABCDU);
    EXPECT_EQ(ports[1].serialNumber, "CLEAN99");

    EXPECT_EQ(ports[2].vid, 0U);
    EXPECT_EQ(ports[2].pid, 0U);
    EXPECT_TRUE(ports[2].serialNumber.empty());

    EXPECT_EQ(ports[3].vid, 0x0483U);
    EXPECT_EQ(ports[3].pid, 0x5740U);
    EXPECT_TRUE(ports[3].serialNumber.empty());
}

// RegQueryValueExW doesn't promise a terminating NUL: a name that fills the
// enumerator's whole buffer without one is read to the buffer's end, no further.
TEST(
    SerialEnumeratorWindowsTest,
    ReadsAnUnterminatedPortNameOnlyToTheBufferEnd
)
{
    FakeSetupApi       fake;
    const std::wstring fullName(64U, L'A');
    fake.addDevice({.portName = fullName, .bPortNameUnterminated = true});
    fake.addDevice({.portName = L"COM7", .bPortNameUnterminated = true});

    const auto ports = enumerate(fake);

    ASSERT_EQ(ports.size(), 2U);
    EXPECT_EQ(ports[0].port, std::string(64U, 'A'));
    EXPECT_EQ(ports[1].port, "COM7");
}

TEST(
    SerialEnumeratorWindowsTest,
    SkipsMissingEmptyOrWrongTypePortNamesAndKeepsNonComNames
)
{
    FakeSetupApi fake;
    // Missing PortName registry value.
    fake.addDevice({});
    // RegQueryValueExW returns an error.
    fake.addDevice(
        {.regQueryStatus = ERROR_ACCESS_DENIED, .portName = L"COM9"}
    );
    // Wrong registry value type (REG_DWORD instead of REG_SZ / REG_EXPAND_SZ).
    fake.addDevice({.portNameType = REG_DWORD, .portName = L"COM10"});
    // Empty PortName string.
    fake.addDevice({.portName = L""});
    // Non-COMx PortName (e.g. a virtual port driver under
    // GUID_DEVINTERFACE_COMPORT) is not filtered out by the enumerator.
    fake.addDevice({.portName = L"CNCB0"});

    const auto ports = enumerate(fake);

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "CNCB0");
}

TEST(
    SerialEnumeratorWindowsTest,
    ReturnsEmptyWhenSetupDiGetClassDevsFails
)
{
    FakeSetupApi fake;
    fake.addDevice({.portName = L"COM3"});
    fake.failGetClassDevs();

    EXPECT_TRUE(enumerate(fake).empty());
}

TEST(
    SerialEnumeratorWindowsTest,
    ReturnsEmptyWhenNoDevicesArePresent
)
{
    FakeSetupApi fake;
    EXPECT_TRUE(enumerate(fake).empty());
}

TEST(
    SerialEnumeratorWindowsTest,
    SkipsDeviceWhenOpenDevRegKeyFailsWithoutLeaking
)
{
    FakeSetupApi fake;
    fake.addDevice({.bOpenRegKeyFails = true, .portName = L"COM3"});
    fake.addDevice({.portName = L"COM4"});

    const auto ports = enumerate(fake);

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "COM4");
}

TEST(
    SerialEnumeratorWindowsTest,
    KeepsPortWhenInstanceIdAndPropertiesFail
)
{
    FakeSetupApi fake;
    // Instance ID fails; BusReportedDeviceDesc fails on data fetch;
    // SPDRP_MFG and SPDRP_FRIENDLYNAME fail on data fetch; SPDRP_DEVICEDESC
    // succeeds.
    fake.addDevice(
        {
            .portName                 = L"COM8",
            .bInstanceIdFails         = true,
            .registryProps            = {{SPDRP_MFG, L"Ignored"},
                                         {SPDRP_FRIENDLYNAME, L"Ignored"},
                                         {SPDRP_DEVICEDESC, L"Device Desc"}},
            .failRegistryPropDataCall = {SPDRP_MFG, SPDRP_FRIENDLYNAME},
            .busReportedDesc          = L"Ignored Bus Desc",
            .bFailBusDescDataCall     = true,
        }
    );
    // BusReportedDeviceDesc reports fewer bytes than a wchar_t, and
    // SPDRP_MFG returns an empty wide string (only NUL).
    fake.addDevice(
        {
            .portName         = L"COM9",
            .registryProps    = {{SPDRP_MFG, L""},
                                 {SPDRP_FRIENDLYNAME, L"Friendly"}},
            .bBusDescTooSmall = true,
        }
    );

    const auto ports = enumerate(fake);

    ASSERT_EQ(ports.size(), 2U);
    EXPECT_EQ(ports[0].port, "COM8");
    EXPECT_EQ(ports[0].vid, 0U);
    EXPECT_EQ(ports[0].pid, 0U);
    EXPECT_TRUE(ports[0].serialNumber.empty());
    EXPECT_TRUE(ports[0].manufacturer.empty());
    EXPECT_EQ(ports[0].product, "Device Desc");

    EXPECT_EQ(ports[1].port, "COM9");
    EXPECT_TRUE(ports[1].manufacturer.empty());
    EXPECT_EQ(ports[1].product, "Friendly");
}

TEST(
    SerialEnumeratorWindowsTest,
    ListsTheRealSystemsPorts
)
{
    // Whatever this Windows machine has: every port listed has a non-empty
    // name.
    for (const SerialPortInfo &info : enumeratePlatformSerialPorts())
    {
        EXPECT_FALSE(info.port.empty());
    }
}
