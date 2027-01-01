#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_CONTEXT_PROBE_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_CONTEXT_PROBE_H

#if !defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#error Multi-AP context preparation is acceptance-only
#endif

#include "ap_multi_memory_probe.h"
#include "ap_multi_trampoline_images.h"
#include "ap_startup_prepare.h"

namespace YuanxiangOS::Platform::ApStartup::MultiContextProbe {

inline Preparation::LaunchResources resources[SlotCount]{};
inline StartupContext contexts[SlotCount]{};
inline bool attempted = false;

// Preparation-only entry. No operational AP execution is authorized.
[[noreturn]] inline void unpublished_entry(StartupContext*) {
    Preparation::park();
}

inline bool prepare_one(uint32_t id, Preparation::LaunchResources* resource_set = resources,
                        StartupContext* context_set = contexts,
                        void (*entry_point)(StartupContext*) = unpublished_entry) {
    if (!id || id > SlotCount || !resource_set || !context_set || !entry_point) return false;
    const auto& table = CpuTopology::runtime_table();
    const auto* bsp = table.get(0);
    const auto* cpu = table.get(id);
    const auto* slot = MultiMemoryProbe::claims.slot(id);
    const auto* claim = MultiMemoryProbe::claims.get(id);
    if (!bsp || !cpu || !slot || !claim ||
        cpu->state != CpuRuntime::State::Discovered ||
        cpu->apic_id != slot->apic_id || claim->state() != ClaimState::Claimed ||
        claim->address() != slot->address || claim->vector() != slot->vector) return false;
    const uintptr_t root = Memory::VirtualMemory::kernel_directory();
    if (!valid_kernel_address(root) || (root & 0xfffu) ||
        Memory::VirtualMemory::active_directory() != root) return false;
    const uintptr_t entry = reinterpret_cast<uintptr_t>(entry_point);
    const uintptr_t terminal = reinterpret_cast<uintptr_t>(&ap_terminal_exception64);
    if (!Memory::VirtualMemory::supervisor_executable(root, slot->address) ||
        !Memory::VirtualMemory::supervisor_executable(root, entry) ||
        !Memory::VirtualMemory::supervisor_executable(root, terminal)) return false;
    uint32_t efer_low = 0, efer_high = 0;
    asm volatile("rdmsr" : "=a"(efer_low), "=d"(efer_high) : "c"(0xc0000080u));
    if ((efer_low & 0x500u) != 0x500u) return false;
    auto& resource = resource_set[id - 1];
    if (!resource.cpu.prepare(*cpu, Preparation::stack_ops) ||
        !resource.cpu.prepare_descriptors() || !resource.exception_idt.prepare(terminal)) return false;
    auto& context = context_set[id - 1];
    context = {StartupContextMagic, StartupContextVersion,
        static_cast<uint32_t>(root), id, cpu->apic_id,
        (efer_low >> 11) & 1u, resource.cpu.kernel_stack_top(), entry,
        reinterpret_cast<uintptr_t>(&resource),
        static_cast<uint32_t>(StartupStage::Armed), UINT32_MAX, 0};
    const bool valid = valid_context(context, bsp->apic_id);
    context.stage = static_cast<uint32_t>(StartupStage::Empty);
    if (!valid) return false;
    const auto& descriptors = resource.cpu.descriptors();
    const auto& tss = descriptors.tss();
    if (resource.cpu.logical_id() != id || resource.cpu.apic_id() != cpu->apic_id ||
        tss.rsp0 != resource.cpu.kernel_stack_top() ||
        tss.ist[0] != resource.cpu.ist_stack_top() || tss.iomap_base != 104 ||
        ((descriptors.table()[5] >> 40) & 0xffu) != 0x89u ||
        resource.exception_idt.pointer().limit != 4095 ||
        resource.exception_idt.pointer().base != reinterpret_cast<uintptr_t>(resource.exception_idt.entries())) return false;
    for (uint32_t vector = 0; vector < 256; ++vector) {
        const auto& gate = resource.exception_idt.entries()[vector];
        const uint64_t handler = uint64_t(gate.offset_low) |
            (uint64_t(gate.offset_middle) << 16) | (uint64_t(gate.offset_high) << 32);
        if (handler != terminal || gate.selector != 0x08 || gate.ist != 1 ||
            gate.attributes != 0x8e || gate.reserved != 0) return false;
    }
    return true;
}

inline bool distinct_resources(uint32_t count,
                               const Preparation::LaunchResources* resource_set = resources,
                               const StartupContext* context_set = contexts) {
    if (!resource_set || !context_set) return false;
    if (count > SlotCount) return false;
    constexpr uintptr_t bytes = CpuRuntime::PrivateStackPages * CpuRuntime::StackPageBytes;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& a = resource_set[i];
        if (a.cpu.state() != CpuRuntime::ResourceState::Prepared ||
            !a.cpu.base() || !a.exception_idt.prepared()) return false;
        for (uint32_t j = i + 1; j < count; ++j) {
            const auto& b = resource_set[j];
            if (!(a.cpu.base() + bytes <= b.cpu.base() || b.cpu.base() + bytes <= a.cpu.base()) ||
                a.cpu.descriptors().pointer().base == b.cpu.descriptors().pointer().base ||
                &a.cpu.descriptors().tss() == &b.cpu.descriptors().tss() ||
                a.exception_idt.pointer().base == b.exception_idt.pointer().base ||
                context_set[i].resource == context_set[j].resource ||
                context_set[i].stack_top == context_set[j].stack_top) return false;
        }
    }
    return true;
}

inline bool write_context(uint32_t id, const StartupContext* context_set = contexts) {
    if (!context_set || !id || id > SlotCount) return false;
    const auto* slot = MultiMemoryProbe::claims.slot(id);
    const auto* claim = MultiMemoryProbe::claims.get(id);
    if (!slot || !claim || claim->state() != ClaimState::Claimed ||
        claim->address() != slot->address ||
        context_set[id - 1].stage != static_cast<uint32_t>(StartupStage::Empty)) return false;
    const auto* image = MultiImages::image(id, slot->address);
    if (!image) return false;
    auto* page = reinterpret_cast<volatile uint8_t*>(uintptr_t(slot->address));
    const auto* context_bytes = reinterpret_cast<const uint8_t*>(&context_set[id - 1]);
    // Clear the handshake before copying executable content.
    for (uint32_t i = StartupContextOffset; i < SlotBytes; ++i) page[i] = 0;
    for (uint32_t i = 0; i < StartupContextOffset; ++i) page[i] = image[i];
    for (uint32_t i = 0; i < sizeof(StartupContext); ++i) page[StartupContextOffset + i] = context_bytes[i];
    asm volatile("" ::: "memory");
    return true;
}

inline bool verify_context(uint32_t id, const StartupContext* context_set = contexts) {
    if (!context_set || !id || id > SlotCount) return false;
    const auto* slot = MultiMemoryProbe::claims.slot(id);
    if (!slot) return false;
    const auto* image = MultiImages::image(id, slot->address);
    if (!image) return false;
    const auto* page = reinterpret_cast<const volatile uint8_t*>(uintptr_t(slot->address));
    const auto* expected = reinterpret_cast<const uint8_t*>(&context_set[id - 1]);
    for (uint32_t i = 0; i < StartupContextOffset; ++i)
        if (page[i] != image[i]) return false;
    for (uint32_t i = 0; i < sizeof(StartupContext); ++i)
        if (page[StartupContextOffset + i] != expected[i]) return false;
    for (uint32_t i = StartupContextOffset + sizeof(StartupContext); i < SlotBytes; ++i)
        if (page[i] != 0) return false;
    return true;
}

inline void restore_context(uint32_t id) {
    auto* page = reinterpret_cast<volatile uint8_t*>(uintptr_t(MultiMemoryProbe::claims.slot(id)->address));
    for (uint32_t i = 0; i < SlotBytes; ++i) page[i] = SlotPayload::expected_byte(id - 1, i);
    asm volatile("" ::: "memory");
}

enum class Result : uint8_t { Denied, NoAuxiliaryCpu, Passed, Failed };

inline Result run(bool authorized, bool memory_verified) {
    if (!authorized || attempted || !memory_verified ||
        Boot::state().firmware_bits != 0 || Boot::state().boot_services_active ||
        CpuTopology::status() != CpuTopology::Status::Ready ||
        CpuTopology::runtime_table().online_count() != 1) return Result::Denied;
    attempted = true;
    const uint32_t count = MultiMemoryProbe::claims.count();
    if (!count) return Result::NoAuxiliaryCpu;
    if (count > SlotCount || !MultiImages::valid() ||
        !MultiMemoryProbe::all_payloads_valid()) return Result::Failed;
    const auto before = Memory::PhysicalMemory::stats();
    bool ok = MultiMemoryProbe::acquire_all();
    uint32_t touched = 0;
    if (ok) {
        for (uint32_t id = 1; id <= count; ++id) {
            if (!prepare_one(id)) { ok = false; break; }
        }
    }
    if (ok) ok = distinct_resources(count);
    if (ok) {
        const auto allocated = Memory::PhysicalMemory::stats();
        const uint32_t pages = count * CpuRuntime::PrivateStackPages;
        ok = allocated.allocated_pages == before.allocated_pages + pages &&
            allocated.free_pages + pages == before.free_pages &&
            allocated.total_pages == before.total_pages &&
            allocated.reserved_pages == before.reserved_pages;
    }
    if (ok) {
        for (uint32_t id = 1; id <= count; ++id) {
            if (!write_context(id)) { ok = false; break; }
            ++touched;
        }
    }
    if (ok) {
        for (uint32_t id = 1; id <= count; ++id)
            if (!verify_context(id)) ok = false;
        for (uint32_t index = count; index < SlotCount; ++index)
            if (!MultiMemoryProbe::valid_payload(index)) ok = false;
    }
    // No resource has been published. Restore physical pages before
    // releasing their claims or reclaiming the referenced private stacks.
    for (uint32_t id = 1; id <= touched; ++id) restore_context(id);
    if (!MultiMemoryProbe::release_all()) ok = false;
    for (uint32_t id = count; id > 0; --id) {
        auto& resource = resources[id - 1];
        const auto* claim = MultiMemoryProbe::claims.get(id);
        if (!claim || claim->state() != ClaimState::Empty) {
            resource.cpu.quarantine();
            ok = false;
        } else if (!resource.cpu.release_unstarted(Preparation::stack_ops)) {
            ok = false;
        }
    }
    const auto after = Memory::PhysicalMemory::stats();
    if (before.total_pages != after.total_pages ||
        before.free_pages != after.free_pages ||
        before.reserved_pages != after.reserved_pages ||
        before.allocated_pages != after.allocated_pages ||
        !MultiMemoryProbe::all_payloads_valid() ||
        Memory::VirtualMemory::translate(Memory::VirtualMemory::kernel_directory(), 0).present ||
        CpuTopology::runtime_table().online_count() != 1) ok = false;
    return ok ? Result::Passed : Result::Failed;
}
}
#endif
