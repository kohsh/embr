/**
 * @file SerialEnumeratorSystem_windows.h
 * @ingroup embr_link_serial
 * @brief Private table of the Win32 SetupAPI and Registry functions
 *        `SerialEnumerator_windows.cpp` calls, so that a test can replace them.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/link/serial/SerialDiscovery.h>

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <setupapi.h>

/* ==== Standard Library Includes =========================================== */
#include <vector>

namespace embr::link
{

/**
 * @brief Every SetupAPI and Registry function the Windows enumerator calls.
 *        The defaults are the system's own.
 *
 * `WideCharToMultiByte` isn't in it: it works the same without hardware.
 */
struct SerialEnumeratorSystem
{
    decltype(&::SetupDiGetClassDevsW) pSetupDiGetClassDevsW =
        &::SetupDiGetClassDevsW;
    decltype(&::SetupDiEnumDeviceInfo) pSetupDiEnumDeviceInfo =
        &::SetupDiEnumDeviceInfo;
    decltype(&::SetupDiOpenDevRegKey) pSetupDiOpenDevRegKey =
        &::SetupDiOpenDevRegKey;
    decltype(&::RegQueryValueExW) pRegQueryValueExW = &::RegQueryValueExW;
    decltype(&::RegCloseKey)      pRegCloseKey      = &::RegCloseKey;
    decltype(&::SetupDiGetDeviceInstanceIdW) pSetupDiGetDeviceInstanceIdW =
        &::SetupDiGetDeviceInstanceIdW;
    decltype(&::SetupDiGetDeviceRegistryPropertyW)
                                           pSetupDiGetDeviceRegistryPropertyW =
                                               &::SetupDiGetDeviceRegistryPropertyW;
    decltype(&::SetupDiGetDevicePropertyW) pSetupDiGetDevicePropertyW =
        &::SetupDiGetDevicePropertyW;
    decltype(&::SetupDiDestroyDeviceInfoList) pSetupDiDestroyDeviceInfoList =
        &::SetupDiDestroyDeviceInfoList;
};

/**
 * @brief `enumeratePlatformSerialPorts()` through @p system, which is only
 *        used during the call.
 */
std::vector<SerialPortInfo>
enumeratePlatformSerialPorts(const SerialEnumeratorSystem &system);

} // namespace embr::link
