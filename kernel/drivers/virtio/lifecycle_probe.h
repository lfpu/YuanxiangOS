#ifndef YUANXIANGOS_VIRTIO_LIFECYCLE_PROBE_H
#define YUANXIANGOS_VIRTIO_LIFECYCLE_PROBE_H

#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
#include "../../platform/device_registry.h"
#include "../../memory/physical_memory.h"
#include "../../port.h"

namespace YuanxiangOS::Virtio::LifecycleProbe {

inline void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

inline bool inspect(Platform::DriverKind driver, Platform::DeviceRecord& record) {
    unsigned matches = 0;
    for (uint32_t i = 0; i < Platform::devices().count(); ++i) {
        Platform::DeviceRecord candidate{};
        if (!Platform::devices().enumerate(i, candidate)) return false;
        if (candidate.driver != driver) continue;
        record = candidate;
        ++matches;
    }
    return matches == 1;
}

inline bool same_resources(const Platform::DeviceRecord& a, const Platform::DeviceRecord& b) {
    if (a.id != b.id || a.driver != b.driver || a.resource_count != b.resource_count) return false;
    if (a.pci.bus != b.pci.bus || a.pci.slot != b.pci.slot || a.pci.function != b.pci.function ||
        a.pci.vendor != b.pci.vendor || a.pci.device != b.pci.device) return false;
    for (uint32_t i = 0; i < a.resource_count; ++i) {
        const auto& x = a.resources[i];
        const auto& y = b.resources[i];
        if (x.base != y.base || x.length != y.length || x.bar != y.bar ||
            x.address64 != y.address64 || x.prefetchable != y.prefetchable) return false;
    }
    return true;
}

template<class Stop, class Start, class Ready, class Verify>
bool quarantine(Platform::DriverKind driver, Stop stop, Start start, Ready ready, Verify verify) {
    Platform::DeviceRecord original{};
    if (!ready() || !inspect(driver, original) || original.state != Platform::DeviceState::Active ||
        !original.resource_count) return false;
    const auto baseline = Memory::PhysicalMemory::stats();
    stop();
    Platform::DeviceRecord isolated{};
    if (ready() || !inspect(driver, isolated) || !same_resources(original, isolated) ||
        isolated.state != Platform::DeviceState::Quarantined ||
        isolated.error != Platform::DeviceError::ResetUnconfirmed) return false;
    if (Platform::PCI::read16(original.pci, 4) & 4u) return false;
    if (Platform::devices().resource_probe_allowed(original.pci) ||
        Platform::devices().begin_probe(original.id, driver)) return false;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        if (start() || ready()) return false;
        stop();
        if (!verify()) return false;
    }
    const auto retained = Memory::PhysicalMemory::stats();
    if (retained.allocated_pages != baseline.allocated_pages || retained.free_pages != baseline.free_pages) return false;
    return inspect(driver, isolated) && same_resources(original, isolated) &&
           isolated.state == Platform::DeviceState::Quarantined &&
           isolated.error == Platform::DeviceError::ResetUnconfirmed;
}

template<class Stop, class Start, class Ready, class Verify>
bool cycles(Platform::DriverKind driver, Stop stop, Start start, Ready ready, Verify verify) {
    Platform::DeviceRecord original{};
    if (!ready() || !inspect(driver, original) || original.state != Platform::DeviceState::Active ||
        !original.resource_count || !verify()) return false;
    const auto baseline = Memory::PhysicalMemory::stats();
    for (unsigned cycle = 0; cycle < 3; ++cycle) {
        stop();
        Platform::DeviceRecord stopped{};
        if (ready() || !inspect(driver, stopped) || !same_resources(original, stopped) ||
            stopped.state != Platform::DeviceState::Stopped || stopped.error != Platform::DeviceError::None) return false;
        if (Platform::PCI::read16(original.pci, 4) & 4u) return false;
        const auto released = Memory::PhysicalMemory::stats();
        if (released.allocated_pages >= baseline.allocated_pages || released.free_pages <= baseline.free_pages) return false;
        if (!start() || !ready() || !verify()) return false;
        Platform::DeviceRecord restarted{};
        if (!inspect(driver, restarted) || !same_resources(original, restarted) ||
            restarted.state != Platform::DeviceState::Active || restarted.error != Platform::DeviceError::None) return false;
        if (!(Platform::PCI::read16(original.pci, 4) & 4u)) return false;
        const auto restored = Memory::PhysicalMemory::stats();
        if (restored.allocated_pages != baseline.allocated_pages || restored.free_pages != baseline.free_pages) return false;
    }
    return true;
}

}
#endif
#endif
