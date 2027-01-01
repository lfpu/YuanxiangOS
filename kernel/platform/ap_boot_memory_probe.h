#ifndef YUANXIANGOS_PLATFORM_AP_BOOT_MEMORY_PROBE_H
#define YUANXIANGOS_PLATFORM_AP_BOOT_MEMORY_PROBE_H

#include "ap_boot_memory_view.h"
#include "../boot/boot_info.h"
#include "../memory/virtual_memory.h"
#include "../memory/physical_memory.h"

extern "C" uint8_t __kernel_start[];
extern "C" uint8_t __kernel_end[];

namespace YuanxiangOS::Platform::ApStartup {
namespace BootMemoryProbe {

enum class Result : uint8_t {
    Unavailable,
    CandidateFound
};

struct Observation {
    Result result;
    uint32_t address;
    uint32_t conventional_end;
    uint32_t ebda_start;
};

// required_address == 0 selects any eligible candidate. Otherwise only
// the explicitly requested page is evaluated against all existing checks.
inline Observation inspect(uint32_t required_address = 0,
                           bool (*candidate_validator)(const MemoryView&, uint32_t) = nullptr) {
    Observation result{};
    const auto* info = Boot::info();
    const auto& boot = Boot::state();
    if (!info || boot.boot_services_active || !boot.raw_address || !boot.raw_size ||
        !Memory::PhysicalMemory::ready() || !Memory::VirtualMemory::ready()) return result;
    if (!(info->flags & MultibootMemoryMapFlag) || !info->mmap_addr ||
        !info->mmap_length || info->mmap_length > MaxMemoryMapBytes ||
        uint64_t(info->mmap_addr) + info->mmap_length > 0x100000000ULL) return result;
    const uintptr_t root = Memory::VirtualMemory::kernel_directory();
    if (!root || Memory::VirtualMemory::active_directory() != root) return result;

    BootExclusions exclusions;
    const uintptr_t kernel_start = reinterpret_cast<uintptr_t>(__kernel_start);
    const uintptr_t kernel_end = reinterpret_cast<uintptr_t>(__kernel_end);
    if (kernel_end <= kernel_start ||
        !exclusions.add(kernel_start, kernel_end - kernel_start) ||
        !exclusions.add(boot.raw_address, boot.raw_size) ||
        !exclusions.add(reinterpret_cast<uintptr_t>(info), sizeof(*info)) ||
        !exclusions.add(info->mmap_addr, info->mmap_length)) return result;
    if ((info->flags & (1u << 2)) && !exclusions.add(info->cmdline, 4096)) return result;
    if ((info->flags & (1u << 9)) && !exclusions.add(info->boot_loader_name, 4096)) return result;
    if (info->flags & MultibootModulesFlag) {
        if (info->mods_count > Boot::MaxModules || !info->mods_addr ||
            uint64_t(info->mods_addr) + uint64_t(info->mods_count) * sizeof(MultibootModule) > 0x100000000ULL ||
            !exclusions.add(info->mods_addr, uint64_t(info->mods_count) * sizeof(MultibootModule))) return result;
        const auto* modules = reinterpret_cast<const MultibootModule*>(uintptr_t(info->mods_addr));
        for (uint32_t i = 0; i < info->mods_count; ++i) {
            const auto& module = modules[i];
            if (!module.start || module.end <= module.start ||
                !exclusions.add(module.start, module.end - module.start) ||
                !exclusions.add(module.string, 4096)) return result;
        }
    }
    if ((info->flags & MultibootFramebufferFlag) &&
        !exclusions.add(info->framebuffer_addr, uint64_t(info->framebuffer_pitch) * info->framebuffer_height)) return result;

    // Consume the early read-only snapshot without remapping page zero.
    uint16_t conventional_kib = 0, ebda_segment = 0;
    if (!Boot::legacy_memory_bounds(conventional_kib, ebda_segment) ||
        !decode_conventional_bounds(conventional_kib, ebda_segment,
                                    result.conventional_end, result.ebda_start)) return result;
    const auto view = exclusions.view(
        reinterpret_cast<const uint8_t*>(uintptr_t(info->mmap_addr)), info->mmap_length,
        result.conventional_end, result.ebda_start);
    for (uint32_t address = LowMemoryStart; address < LowMemoryEnd; address += TrampolinePageBytes) {
        if (required_address && address != required_address) continue;
        if (!eligible_page(view, address)) continue;
        const auto mapping = Memory::VirtualMemory::translate(root, address);
        if (!mapping.present || !mapping.writable || mapping.user || mapping.physical != address) continue;
        if (Memory::VirtualMemory::translate(root, 0).present) return Observation{};
        if (candidate_validator && !candidate_validator(view, address)) continue;
        result.address = address;
        result.result = Result::CandidateFound;
        return result;
    }
    return result;
}

}
}
#endif
