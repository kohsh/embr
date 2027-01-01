/**
 * @file SerialEnumeratorTest_macos.cpp
 * @brief Unit tests for the macOS serial port enumerator, against a fake IOKit
 *        registry.
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumerator.h"
#include "SerialEnumeratorSystem_macos.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== System Includes ===================================================== */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/serial/IOSerialKeys.h>
#include <IOKit/usb/IOUSBLib.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace
{

using embr::link::enumeratePlatformSerialPorts;
using embr::link::SerialEnumeratorSystem;
using embr::link::SerialPortInfo;

constexpr const char *kVendorName   = "USB Vendor Name";
constexpr const char *kProductName  = "USB Product Name";
constexpr const char *kSerialNumber = "USB Serial Number";

/** @brief A registry property: a CFString or a CFNumber. */
using Property   = std::variant<std::string, int32_t>;
using Properties = std::map<std::string, Property>;

/**
 * @brief An in-memory IOKit registry behind a SerialEnumeratorSystem.
 *
 * As in IOKit, IOIteratorNext() and IORegistryEntryGetParentEntry() give the
 * caller a reference to release, IORegistryEntryCreateCFProperty() a retained
 * value, and IOServiceGetMatchingServices() consumes the matching dictionary.
 * IOKit's functions carry no context, so they find the one live fake through a
 * static pointer.
 */
class FakeRegistry
{
  public:
    FakeRegistry()
    {
        sCurrent = this;
    }
    ~FakeRegistry()
    {
        sCurrent = nullptr;
    }

    FakeRegistry(const FakeRegistry &)            = delete;
    FakeRegistry &operator=(const FakeRegistry &) = delete;

    /** @brief Adds an entry and returns it. A parent of 0 makes it a root. */
    io_registry_entry_t addEntry(
        Properties          properties,
        io_registry_entry_t parent = 0
    )
    {
        const io_registry_entry_t entry = m_nextObject++;
        m_entries[entry]                = {
            .properties = std::move(properties),
            .parent     = parent,
        };
        return entry;
    }

    /** @brief Adds an entry that matches `IOSerialBSDClient`. */
    void addSerialService(
        Properties          properties,
        io_registry_entry_t parent = 0
    )
    {
        m_services.push_back(addEntry(std::move(properties), parent));
    }

    void failMatching()
    {
        m_bMatchingFails = true;
    }
    void failGetServices()
    {
        m_bGetServicesFails = true;
    }

    /** @brief The references the caller still holds. */
    [[nodiscard]] int references() const
    {
        return m_references;
    }

    [[nodiscard]] static SerialEnumeratorSystem system()
    {
        return {
            .pServiceMatching            = &serviceMatching,
            .pServiceGetMatchingServices = &getMatchingServices,
            .pIteratorNext               = &iteratorNext,
            .pEntryCreateCFProperty      = &createProperty,
            .pEntryGetParentEntry        = &getParent,
            .pObjectRetain               = &retain,
            .pObjectRelease              = &release,
        };
    }

  private:
    struct Entry
    {
        Properties          properties;
        io_registry_entry_t parent = 0;
    };

    static constexpr io_iterator_t kIterator = 1;

    static CFMutableDictionaryRef serviceMatching(
        const char *pName
    )
    {
        EXPECT_STREQ(pName, kIOSerialBSDServiceValue);
        if (sCurrent->m_bMatchingFails)
        {
            return nullptr;
        }
        return CFDictionaryCreateMutable(
            kCFAllocatorDefault, 0, nullptr, nullptr
        );
    }

    static kern_return_t getMatchingServices(
        mach_port_t /*mainPort*/,
        CFDictionaryRef pMatching,
        io_iterator_t  *pIterator
    )
    {
        CFRelease(pMatching);
        if (sCurrent->m_bGetServicesFails)
        {
            return KERN_FAILURE;
        }
        ++sCurrent->m_references;
        *pIterator = kIterator;
        return KERN_SUCCESS;
    }

    static io_object_t iteratorNext(
        io_iterator_t iterator
    )
    {
        EXPECT_EQ(iterator, kIterator);
        if (sCurrent->m_nextService == sCurrent->m_services.size())
        {
            return 0;
        }
        ++sCurrent->m_references;
        return sCurrent->m_services[sCurrent->m_nextService++];
    }

    static CFTypeRef createProperty(
        io_registry_entry_t entry,
        CFStringRef         pKey,
        CFAllocatorRef      pAllocator,
        IOOptionBits /*options*/
    )
    {
        const Properties &properties = sCurrent->m_entries.at(entry).properties;
        for (const auto &[name, value] : properties)
        {
            CFStringRef pName = CFStringCreateWithCString(
                pAllocator, name.c_str(), kCFStringEncodingUTF8
            );
            const bool bFound = CFEqual(pName, pKey) != 0U;
            CFRelease(pName);
            if (!bFound)
            {
                continue;
            }
            if (const auto *pText = std::get_if<std::string>(&value))
            {
                return CFStringCreateWithCString(
                    pAllocator, pText->c_str(), kCFStringEncodingUTF8
                );
            }
            return CFNumberCreate(
                pAllocator, kCFNumberSInt32Type, &std::get<int32_t>(value)
            );
        }
        return nullptr;
    }

    static kern_return_t getParent(
        io_registry_entry_t  entry,
        const io_name_t      plane,
        io_registry_entry_t *pParent
    )
    {
        EXPECT_STREQ(plane, kIOServicePlane);
        const io_registry_entry_t parent = sCurrent->m_entries.at(entry).parent;
        if (parent == 0)
        {
            return kIOReturnNoDevice;
        }
        ++sCurrent->m_references;
        *pParent = parent;
        return KERN_SUCCESS;
    }

    static kern_return_t retain(
        io_object_t /*object*/
    )
    {
        ++sCurrent->m_references;
        return KERN_SUCCESS;
    }

    static kern_return_t release(
        io_object_t /*object*/
    )
    {
        --sCurrent->m_references;
        return KERN_SUCCESS;
    }

    inline static FakeRegistry *sCurrent = nullptr;

    std::map<io_registry_entry_t, Entry> m_entries;
    std::vector<io_registry_entry_t>     m_services;
    io_registry_entry_t                  m_nextObject        = 100;
    size_t                               m_nextService       = 0;
    int                                  m_references        = 0;
    bool                                 m_bMatchingFails    = false;
    bool                                 m_bGetServicesFails = false;
};

Properties
callout
(
    const std::string &path
)
{
    return {{kIOCalloutDeviceKey, path}};
}

/** @brief Enumerates @p registry and checks that it kept no reference. */
std::vector<SerialPortInfo>
enumerate
(
    const FakeRegistry &registry
)
{
    std::vector<SerialPortInfo> ports =
        enumeratePlatformSerialPorts(FakeRegistry::system());
    EXPECT_EQ(registry.references(), 0);
    return ports;
}

} // namespace

TEST(
    SerialEnumeratorMacosTest,
    ReadsAUsbPortsIdentityFromItsParents
)
{
    // A CDC port as macOS shows it: the interface has the numbers, the device
    // above it the strings, too.
    FakeRegistry registry;
    const auto   device = registry.addEntry(
        {
            {kUSBVendorID, 0x0483},
            {kUSBProductID, 0x5740},
            {kVendorName, "Example Devices"},
            {kProductName, "Example Port"},
            {kSerialNumber, "EX-0001"},
        }
    );
    const auto interface = registry.addEntry(
        {{kUSBVendorID, 0x0483}, {kUSBProductID, 0x5740}}, device
    );
    const auto driver = registry.addEntry({}, interface);
    registry.addSerialService(callout("/dev/cu.usbmodem101"), driver);

    const auto ports = enumerate(registry);

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "/dev/cu.usbmodem101");
    EXPECT_EQ(ports[0].vid, 0x0483);
    EXPECT_EQ(ports[0].pid, 0x5740);
    EXPECT_EQ(ports[0].manufacturer, "Example Devices");
    EXPECT_EQ(ports[0].product, "Example Port");
    EXPECT_EQ(ports[0].serialNumber, "EX-0001");
}

TEST(
    SerialEnumeratorMacosTest,
    ListsAPortWithoutUsbParents
)
{
    FakeRegistry registry;
    registry.addSerialService(
        callout("/dev/cu.Bluetooth-Incoming-Port"), registry.addEntry({})
    );

    const auto ports = enumerate(registry);

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "/dev/cu.Bluetooth-Incoming-Port");
    EXPECT_EQ(ports[0].vid, 0U);
    EXPECT_EQ(ports[0].pid, 0U);
    EXPECT_TRUE(ports[0].manufacturer.empty());
    EXPECT_TRUE(ports[0].product.empty());
    EXPECT_TRUE(ports[0].serialNumber.empty());
}

TEST(
    SerialEnumeratorMacosTest,
    LeavesOutWhatIsMissingOrOfTheWrongType
)
{
    FakeRegistry registry;
    const auto   device = registry.addEntry(
        {
            {kUSBVendorID, "0x0483"},
            {kUSBProductID, 0x5740},
            {kProductName, 7},
            {kSerialNumber, "EX-0001"},
        }
    );
    registry.addSerialService(callout("/dev/cu.usbmodem101"), device);

    const auto ports = enumerate(registry);

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].vid, 0U);
    EXPECT_EQ(ports[0].pid, 0x5740);
    EXPECT_TRUE(ports[0].manufacturer.empty());
    EXPECT_TRUE(ports[0].product.empty());
    EXPECT_EQ(ports[0].serialNumber, "EX-0001");
}

TEST(
    SerialEnumeratorMacosTest,
    SkipsAServiceWithoutACalloutDevice
)
{
    FakeRegistry registry;
    registry.addSerialService({});
    registry.addSerialService(callout("/dev/cu.usbserial-1"));

    const auto ports = enumerate(registry);

    ASSERT_EQ(ports.size(), 1U);
    EXPECT_EQ(ports[0].port, "/dev/cu.usbserial-1");
}

TEST(
    SerialEnumeratorMacosTest,
    KeepsTwoPortsApart
)
{
    FakeRegistry registry;
    for (const int32_t index : {1, 2})
    {
        const auto device = registry.addEntry(
            {
                {kUSBVendorID, 0x2E8A},
                {kUSBProductID, index},
                {kSerialNumber, "EX-000" + std::to_string(index)},
            }
        );
        registry.addSerialService(
            callout("/dev/cu.usbmodem" + std::to_string(index)), device
        );
    }

    const auto ports = enumerate(registry);

    ASSERT_EQ(ports.size(), 2U);
    EXPECT_EQ(ports[0].port, "/dev/cu.usbmodem1");
    EXPECT_EQ(ports[0].pid, 1U);
    EXPECT_EQ(ports[0].serialNumber, "EX-0001");
    EXPECT_EQ(ports[1].port, "/dev/cu.usbmodem2");
    EXPECT_EQ(ports[1].pid, 2U);
    EXPECT_EQ(ports[1].serialNumber, "EX-0002");
}

TEST(
    SerialEnumeratorMacosTest,
    StopsClimbingAfterFourteenEntries
)
{
    // The service is the first entry looked at, so a device 14 above it is
    // one too far.
    FakeRegistry registry;
    auto         near = registry.addEntry({{kSerialNumber, "near"}});
    auto         far  = registry.addEntry({{kSerialNumber, "far"}});
    for (int i = 0; i < 12; ++i)
    {
        near = registry.addEntry({}, near);
        far  = registry.addEntry({}, far);
    }
    registry.addSerialService(callout("/dev/cu.near"), near);
    registry.addSerialService(
        callout("/dev/cu.far"), registry.addEntry({}, far)
    );

    const auto ports = enumerate(registry);

    ASSERT_EQ(ports.size(), 2U);
    EXPECT_EQ(ports[0].serialNumber, "near");
    EXPECT_TRUE(ports[1].serialNumber.empty());
}

TEST(
    SerialEnumeratorMacosTest,
    FindsNothingWhenIOKitFails
)
{
    {
        FakeRegistry registry;
        registry.addSerialService(callout("/dev/cu.usbmodem101"));
        registry.failMatching();
        EXPECT_TRUE(enumerate(registry).empty());
    }
    {
        FakeRegistry registry;
        registry.addSerialService(callout("/dev/cu.usbmodem101"));
        registry.failGetServices();
        EXPECT_TRUE(enumerate(registry).empty());
    }
}

TEST(
    SerialEnumeratorMacosTest,
    ListsTheRealSystemsPorts
)
{
    // Whatever this Mac has: every port listed has a callout device.
    for (const SerialPortInfo &info : enumeratePlatformSerialPorts())
    {
        EXPECT_TRUE(info.port.starts_with("/dev/")) << info.port;
    }
}
