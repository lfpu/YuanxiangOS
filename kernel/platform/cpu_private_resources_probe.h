#ifndef YUANXIANGOS_PLATFORM_CPU_PRIVATE_RESOURCES_PROBE_H
#define YUANXIANGOS_PLATFORM_CPU_PRIVATE_RESOURCES_PROBE_H

#include "cpu_private_resources.h"
#include "cpu_topology.h"
#include "../memory/physical_memory.h"
#include "../memory/virtual_memory.h"

namespace YuanxiangOS::Platform::CpuRuntime {
namespace PrivateResourceProbe {

inline uintptr_t allocate(uint32_t pages) {
    return Memory::PhysicalMemory::allocate(pages);
}

inline bool validate(uintptr_t address, uint32_t pages) {
    const uintptr_t root = Memory::VirtualMemory::kernel_directory();
    if (!root || Memory::VirtualMemory::active_directory() != root ||
        !address || !pages || (address & (StackPageBytes - 1u))) return false;
    if (uint64_t(address) >= 0x100000000ULL ||
        uint64_t(pages) * StackPageBytes > 0x100000000ULL - uint64_t(address)) return false;
    for (uint32_t i = 0; i < pages; ++i) {
        const uintptr_t page = address + uintptr_t(i) * StackPageBytes;
        const auto mapping = Memory::VirtualMemory::translate(root, page);
        if (!mapping.present || !mapping.writable || mapping.user || mapping.physical != page) return false;
    }
    return true;
}

inline bool clear(uintptr_t address, uint32_t pages) {
    if (!validate(address, pages)) return false;
    auto* data = reinterpret_cast<volatile uint8_t*>(address);
    for (uint32_t i = 0; i < pages * StackPageBytes; ++i) data[i] = 0;
    return true;
}

inline bool release(uintptr_t address, uint32_t pages) {
    return Memory::PhysicalMemory::release(address, pages);
}

inline bool run() {
    const auto& table = CpuTopology::runtime_table();
    if (!table.initialized() || table.online_count() != 1 || !table.count() ||
        table.count() > MaxRuntimeCpus || !Memory::PhysicalMemory::ready()) return false;
    const StackOperations ops{allocate, validate, clear, release};
    const auto before = Memory::PhysicalMemory::stats();
    PrivateResources resources[MaxRuntimeCpus - 1];
    const uint32_t count = table.count() - 1;
    bool ok = true;
    uint32_t prepared = 0;
    constexpr uintptr_t bytes = PrivateStackPages * StackPageBytes;
    for (uint32_t i = 0; i < count; ++i) {
        auto& resource = resources[i];
        const auto* cpu = table.get(i + 1);
        if (!cpu || !resource.prepare(*cpu, ops)) { ok = false; break; }
        ++prepared;
        if (!resource.prepare_descriptors()) { ok = false; break; }
        const auto base = resource.base();
        const auto& descriptors = resource.descriptors();
        const auto& tss = descriptors.tss();
        if (resource.logical_id() != cpu->logical_id || resource.apic_id() != cpu->apic_id ||
            tss.rsp0 != base + KernelStackPages * StackPageBytes ||
            tss.ist[0] != base + bytes || tss.iomap_base != 104 ||
            ((descriptors.table()[5] >> 40) & 0xffu) != 0x89u) ok = false;
        for (uint32_t j = 0; j < i; ++j) {
            const auto other = resources[j].base();
            if (!(base + bytes <= other || other + bytes <= base)) ok = false;
            if (descriptors.pointer().base == resources[j].descriptors().pointer().base ||
                &tss == &resources[j].descriptors().tss()) ok = false;
        }
        if (!ok) break;
        auto* data = reinterpret_cast<volatile uint8_t*>(base);
        for (uintptr_t j = 0; j < bytes; ++j) {
            if (data[j] != 0) { ok = false; break; }
        }
        for (uint32_t page = 0; page < PrivateStackPages; ++page) {
            data[page * StackPageBytes] = static_cast<uint8_t>(i + 1);
            data[(page + 1) * StackPageBytes - 1] = static_cast<uint8_t>(0xa0u + page);
        }
        if (!ok) break;
    }
    const auto allocated = Memory::PhysicalMemory::stats();
    if (allocated.allocated_pages != before.allocated_pages + prepared * PrivateStackPages ||
        allocated.free_pages + prepared * PrivateStackPages != before.free_pages) ok = false;
    for (uint32_t i = 0; i < prepared; ++i) {
        const auto* data = reinterpret_cast<const volatile uint8_t*>(resources[i].base());
        for (uint32_t page = 0; page < PrivateStackPages; ++page) {
            if (data[page * StackPageBytes] != i + 1 ||
                data[(page + 1) * StackPageBytes - 1] != 0xa0u + page) ok = false;
        }
    }
    for (uint32_t i = prepared; i > 0; --i) {
        if (!resources[i - 1].release_unstarted(ops)) ok = false;
    }
    const auto after = Memory::PhysicalMemory::stats();
    return ok && prepared == count && before.free_pages == after.free_pages &&
        before.allocated_pages == after.allocated_pages && before.reserved_pages == after.reserved_pages &&
        table.online_count() == 1;
}

}
}
#endif
