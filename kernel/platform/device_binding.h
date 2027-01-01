#ifndef YUANXIANGOS_PLATFORM_DEVICE_BINDING_H
#define YUANXIANGOS_PLATFORM_DEVICE_BINDING_H

#include "device_registry.h"

namespace YuanxiangOS::Platform {

// Persistent driver ownership token for the boot-lifetime registry.
// The driver must explicitly confirm stop/reset before releasing ownership.
// No destructor silently releases hardware resources.
class DeviceBinding {
public:
    DeviceBinding() = default;
    DeviceBinding(const DeviceBinding&) = delete;
    DeviceBinding& operator=(const DeviceBinding&) = delete;

    bool begin(const PCIDevice& pci, DriverKind kind) {
        if (id_ || kind == DriverKind::None) return false;
        const DeviceId id = devices().find(pci);
        if (!id || !devices().begin_probe(id, kind)) return false;
        id_ = id;
        kind_ = kind;
        return true;
    }

    bool held() const { return id_ != InvalidDeviceId; }
    DeviceId id() const { return id_; }
    DriverKind driver() const { return kind_; }

    bool add_resource(uint8_t bar, const PCIMemoryResource& resource) {
        return held() && devices().add_resource(id_, kind_, bar, resource);
    }

    bool activate() {
        return held() && devices().activate(id_, kind_);
    }

    bool fail(DeviceError error, bool quiesced) {
        if (!held() || !devices().fail(id_, kind_, error, quiesced)) return false;
        clear();
        return true;
    }

    bool stop(bool quiesced) {
        if (!held() || !devices().stop(id_, kind_, quiesced)) return false;
        clear();
        return true;
    }

private:
    void clear() { id_ = InvalidDeviceId; kind_ = DriverKind::None; }
    DeviceId id_ = InvalidDeviceId;
    DriverKind kind_ = DriverKind::None;
};

}
#endif
