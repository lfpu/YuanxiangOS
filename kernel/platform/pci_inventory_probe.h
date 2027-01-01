#ifndef YUANXIANGOS_PLATFORM_PCI_INVENTORY_PROBE_H
#define YUANXIANGOS_PLATFORM_PCI_INVENTORY_PROBE_H

#if defined(__x86_64__)
#include "pci.h"
#include "device_registry.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Platform::PCIInventoryProbe {
namespace Detail {
struct Snapshot {
    DeviceRecord record;
    uint16_t command;
    uint32_t bars[6];
    uint16_t interrupt_route;
};

// Static storage avoids placing the entire PCI inventory on the kernel stack.
inline Snapshot snapshots[MaxRegisteredDevices]{};

inline bool same_record(const DeviceRecord& a, const DeviceRecord& b) {
    if (a.id != b.id || a.state != b.state || a.driver != b.driver ||
        a.error != b.error || a.presence != b.presence ||
        a.resource_count != b.resource_count) return false;
    if (a.pci.bus != b.pci.bus || a.pci.slot != b.pci.slot ||
        a.pci.function != b.pci.function || a.pci.vendor != b.pci.vendor ||
        a.pci.device != b.pci.device || a.pci.class_code != b.pci.class_code ||
        a.pci.subclass != b.pci.subclass) return false;
    for (uint32_t i = 0; i < a.resource_count; ++i) {
        const auto& x = a.resources[i];
        const auto& y = b.resources[i];
        if (x.base != y.base || x.length != y.length || x.bar != y.bar ||
            x.address64 != y.address64 || x.prefetchable != y.prefetchable) return false;
    }
    return true;
}
}

// Run explicitly in BSP main context with a stable virtual hardware topology.
// This is a read-only inventory consistency test, not a hotplug handler.
inline bool run() {
    using namespace Detail;
    const uint32_t count = devices().count();
    if (!count || count > MaxRegisteredDevices) return false;
    const auto baseline = Memory::PhysicalMemory::stats();
    const auto event_sequence = devices().event_sequence();
    const auto pending_events = devices().pending_events();
    if (devices().events_overflowed()) return false;
    uint32_t active_count = 0;
    for (uint32_t i = 0; i < count; ++i) {
        auto& entry = snapshots[i];
        if (!devices().enumerate(i, entry.record) ||
            entry.record.presence != DevicePresence::Present) return false;
        const auto& pci = entry.record.pci;
        entry.command = PCI::read16(pci, 4);
        if (entry.command == UINT16_MAX) return false;
        for (uint8_t bar = 0; bar < 6; ++bar)
            entry.bars[bar] = PCI::read32(pci, uint8_t(0x10 + bar * 4));
        entry.interrupt_route = PCI::read16(pci, 0x3c);
        if (entry.record.state == DeviceState::Active) {
            ++active_count;
            if (devices().resource_probe_allowed(pci)) return false;
        }
    }
    for (unsigned cycle = 0; cycle < 3; ++cycle) {
        PCI::InventoryReport report{};
        if (!PCI::rescan_inventory(report) || devices().count() != count ||
            report.present != count || report.missing || report.identity_changed ||
            report.discovered || report.rejected) return false;
        uint32_t current_active = 0;
        for (uint32_t i = 0; i < count; ++i) {
            const auto& entry = snapshots[i];
            DeviceRecord current{};
            if (!devices().enumerate(i, current) || !same_record(entry.record, current) ||
                devices().find(current.pci) != current.id) return false;
            if (PCI::read16(current.pci, 4) != entry.command ||
                PCI::read16(current.pci, 0x3c) != entry.interrupt_route) return false;
            for (uint8_t bar = 0; bar < 6; ++bar)
                if (PCI::read32(current.pci, uint8_t(0x10 + bar * 4)) != entry.bars[bar]) return false;
            if (current.state == DeviceState::Active) {
                ++current_active;
                if (devices().resource_probe_allowed(current.pci)) return false;
            }
        }
        if (current_active != active_count || devices().events_overflowed() ||
            devices().event_sequence() != event_sequence ||
            devices().pending_events() != pending_events) return false;
        const auto after = Memory::PhysicalMemory::stats();
        if (after.allocated_pages != baseline.allocated_pages ||
            after.free_pages != baseline.free_pages ||
            after.reserved_pages != baseline.reserved_pages) return false;
    }
    return true;
}
}
#endif
#endif
