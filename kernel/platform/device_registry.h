#ifndef YUANXIANGOS_PLATFORM_DEVICE_REGISTRY_H
#define YUANXIANGOS_PLATFORM_DEVICE_REGISTRY_H

#include <stdint.h>
#include "pci.h"
#include "device_event_queue.h"

namespace YuanxiangOS::Platform {

using DeviceId = uint32_t;
constexpr DeviceId InvalidDeviceId = 0;
constexpr uint32_t MaxRegisteredDevices = 256;
constexpr uint32_t MaxDeviceResources = 6;

enum class DeviceState : uint8_t {
    Discovered,
    Probing,
    Active,
    Stopped,
    Failed,
    Quarantined
};

enum class DriverKind : uint8_t {
    None,
    E1000,
    VirtioNet,
    VirtioGpu,
    VirtioBlk,
    SDHCI,
    Other
};

enum class DeviceError : uint8_t {
    None,
    Unsupported,
    ResourceConflict,
    ResourceInvalid,
    TransportFailed,
    FeatureNegotiationFailed,
    DmaAllocationFailed,
    InitializationFailed,
    RuntimeFailed,
    ResetUnconfirmed
};

struct DeviceResource {
    uint64_t base;
    uint64_t length;
    uint8_t bar;
    bool address64;
    bool prefetchable;
};

// Presence is independent of driver ownership and DMA quiescence.
// A missing or replaced device must never be treated as safely stopped.
enum class DevicePresence : uint8_t {
    Present,
    Missing,
    IdentityChanged
};

struct DeviceRecord {
    DeviceId id;
    PCIDevice pci;
    DeviceState state;
    DriverKind driver;
    DeviceError error;
    DevicePresence presence;
    uint8_t resource_count;
    DeviceResource resources[MaxDeviceResources];
};

// Boot-lifetime PCI registry. All operations are restricted to one kernel
// main context. Presence observations do not release driver ownership.
// No automatic removal, physical hotplug, IOMMU or concurrent binding.
class DeviceRegistry {
public:
    DeviceId discover(const PCIDevice& pci);
    DeviceId find(const PCIDevice& pci) const;
    // Record a read-only PCI identity observation. Missing and changed
    // identities remain unavailable until reboot; BDF reuse is unsupported.
    bool observe_presence(DeviceId id, const PCIDevice* observed);
    uint32_t count() const { return count_; }
    // Enable change reporting after the initial boot inventory is established.
    void enable_events() { events_enabled_ = true; }
    bool next_event(DeviceEvent& event) { return events_.pop(event); }
    uint32_t pending_events() const { return events_.count(); }
    bool events_overflowed() const { return events_.overflowed(); }
    uint64_t event_sequence() const { return events_.sequence(); }
    bool acknowledge_event_reconciliation(uint64_t sequence) {
        return events_.acknowledge_reconciliation(sequence);
    }
    bool inspect(DeviceId id, DeviceRecord& output) const;
    bool enumerate(uint32_t index, DeviceRecord& output) const;
    bool begin_probe(DeviceId id, DriverKind driver);
    bool add_resource(DeviceId id, DriverKind driver, uint8_t bar, const PCIMemoryResource& resource);
    bool activate(DeviceId id, DriverKind driver);
    bool stop(DeviceId id, DriverKind driver, bool quiesced);
    bool fail(DeviceId id, DriverKind driver, DeviceError error, bool quiesced);
    bool resource_probe_allowed(const PCIDevice& pci) const;
private:
    DeviceRecord* get(DeviceId id);
    const DeviceRecord* get(DeviceId id) const;
    void publish_event(DeviceId id, DeviceEventKind kind) {
        if (events_enabled_) events_.push(id, kind);
    }
    void update_presence(DeviceRecord& record, DevicePresence presence);
    DeviceEventQueue events_{};
    bool events_enabled_ = false;
    DeviceRecord records_[MaxRegisteredDevices]{};
    uint32_t count_ = 0;
};

// The platform singleton is intentionally independent from individual drivers.
DeviceRegistry& devices();

}
#endif
