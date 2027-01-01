/**
 * @file SerialEnumeratorSystem_macos.h
 * @ingroup embr_link_serial
 * @brief Private table of the IOKit functions `SerialEnumerator_macos.cpp`
 *        calls, so that a test can replace them.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/link/serial/SerialDiscovery.h>

/* ==== System Includes ===================================================== */
#include <IOKit/IOKitLib.h>

/* ==== Standard Library Includes =========================================== */
#include <vector>

namespace embr::link
{

/**
 * @brief Every IOKit function the macOS enumerator calls. The defaults are
 *        the system's own.
 *
 * CoreFoundation isn't in it: it works the same without hardware.
 */
struct SerialEnumeratorSystem
{
    decltype(&::IOServiceMatching) pServiceMatching = &::IOServiceMatching;
    decltype(&::IOServiceGetMatchingServices) pServiceGetMatchingServices =
        &::IOServiceGetMatchingServices;
    decltype(&::IOIteratorNext) pIteratorNext = &::IOIteratorNext;
    decltype(&::IORegistryEntryCreateCFProperty) pEntryCreateCFProperty =
        &::IORegistryEntryCreateCFProperty;
    decltype(&::IORegistryEntryGetParentEntry) pEntryGetParentEntry =
        &::IORegistryEntryGetParentEntry;
    decltype(&::IOObjectRetain)  pObjectRetain  = &::IOObjectRetain;
    decltype(&::IOObjectRelease) pObjectRelease = &::IOObjectRelease;
};

/**
 * @brief `enumeratePlatformSerialPorts()` through @p system, which is only
 *        used during the call.
 */
std::vector<SerialPortInfo>
enumeratePlatformSerialPorts(const SerialEnumeratorSystem &system);

} // namespace embr::link
