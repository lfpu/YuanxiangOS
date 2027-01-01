#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_PREPARE_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_PREPARE_H

#if !defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
#error AP startup preparation is restricted to the acceptance kernel
#endif

#include "ap_boot_fixture_page.h"
#include "ap_startup_context.h"
#include "cpu_private_resources_probe.h"
#include "../arch/x86/ap_exception_idt64.h"

extern "C" const uint8_t ap_trampoline_blob_start[];
extern "C" const uint8_t ap_trampoline_blob_end[];
extern "C" void ap_terminal_exception64();
extern "C" void ap_activate_private_descriptors64(
    const YuanxiangOS::X86::DescriptorTablePointer64*,
    const YuanxiangOS::X86::DescriptorTablePointer64*);

namespace YuanxiangOS::Platform::ApStartup::Preparation {

struct alignas(16) LaunchResources {
    CpuRuntime::PrivateResources cpu;
    X86::ApExceptionIdt64 exception_idt;
};

inline LaunchResources resources{};
inline LaunchResources launch_resources{};
inline bool attempted = false;

inline constexpr CpuRuntime::StackOperations stack_ops{
    CpuRuntime::PrivateResourceProbe::allocate,
    CpuRuntime::PrivateResourceProbe::validate,
    CpuRuntime::PrivateResourceProbe::clear,
    CpuRuntime::PrivateResourceProbe::release
};

[[noreturn]] inline void park() {
    for (;;) asm volatile("cli; hlt" ::: "memory");
}

// Only the dedicated launch resources may be consumed by a real AP.
// The preparation test uses a separate, reclaimable resource instance.
// The AP must never access BSP allocators, logging, IRQ handlers or scheduler.
[[noreturn]] inline void isolated_ap_entry(StartupContext* context) {
    if (reinterpret_cast<uintptr_t>(context) != StartupPageAddress + StartupContextOffset) park();
    const auto& resources = launch_resources;
    if (load_stage(*context) != static_cast<uint32_t>(StartupStage::EnteredLongMode) ||
        context->resource != reinterpret_cast<uintptr_t>(&resources) ||
        context->logical_id != resources.cpu.logical_id() ||
        context->apic_id != resources.cpu.apic_id() ||
        context->observed_apic_id != context->apic_id ||
        resources.cpu.state() != CpuRuntime::ResourceState::Published) {
        publish_stage(*context, StartupStage::Failed);
        park();
    }
    ap_activate_private_descriptors64(&resources.cpu.descriptors().pointer(),
                                      &resources.exception_idt.pointer());
    X86::DescriptorTablePointer64 gdtr{}, idtr{};
    uint16_t tr = 0, cs = 0, ss = 0;
    uintptr_t cr3 = 0, rsp = 0;
    uint64_t flags = 0;
    asm volatile("sgdt %0" : "=m"(gdtr));
    asm volatile("sidt %0" : "=m"(idtr));
    asm volatile("str %0" : "=r"(tr));
    asm volatile("movw %%cs, %0" : "=r"(cs));
    asm volatile("movw %%ss, %0" : "=r"(ss));
    asm volatile("mov %%cr3, %0" : "=r"(cr3));
    asm volatile("mov %%rsp, %0" : "=r"(rsp));
    asm volatile("pushfq; popq %0" : "=r"(flags));
    const auto& expected_gdt = resources.cpu.descriptors().pointer();
    const auto& expected_idt = resources.exception_idt.pointer();
    const volatile uint64_t* gdt = resources.cpu.descriptors().table();
    if (gdtr.base != expected_gdt.base || gdtr.limit != expected_gdt.limit ||
        idtr.base != expected_idt.base || idtr.limit != expected_idt.limit ||
        tr != 0x28 || cs != 0x08 || ss != 0x10 || cr3 != context->cr3 ||
        (flags & (1ULL << 9)) || rsp < resources.cpu.base() || rsp >= context->stack_top ||
        ((gdt[5] >> 40) & 0xffu) != 0x8bu) {
        publish_stage(*context, StartupStage::Failed);
        park();
    }
    publish_stage(*context, StartupStage::PrivateDescriptorsActive);
    publish_stage(*context, StartupStage::Parked);
    park();
}

enum class Result : uint8_t { Denied, Passed, Failed };

inline bool prepare_context(StartupContext& context, LaunchResources& resources) {
    const auto& table = CpuTopology::runtime_table();
    const auto* bsp = table.get(0);
    const auto* ap = table.get(1);
    if (!bsp || !ap || table.online_count() != 1 || ap->apic_id >= 255u ||
        ap->state != CpuRuntime::State::Discovered) return false;
    const uintptr_t root = Memory::VirtualMemory::kernel_directory();
    if (!valid_kernel_address(root) || (root & 0xfffu) ||
        Memory::VirtualMemory::active_directory() != root) return false;
    const uintptr_t entry = reinterpret_cast<uintptr_t>(&isolated_ap_entry);
    const uintptr_t terminal = reinterpret_cast<uintptr_t>(&ap_terminal_exception64);
    const uintptr_t activate = reinterpret_cast<uintptr_t>(&ap_activate_private_descriptors64);
    if (!Memory::VirtualMemory::supervisor_executable(root, StartupPageAddress) ||
        !Memory::VirtualMemory::supervisor_executable(root, entry) ||
        !Memory::VirtualMemory::supervisor_executable(root, terminal) ||
        !Memory::VirtualMemory::supervisor_executable(root, activate)) return false;
    uint32_t efer_low = 0, efer_high = 0;
    asm volatile("rdmsr" : "=a"(efer_low), "=d"(efer_high) : "c"(0xc0000080u));
    if ((efer_low & 0x500u) != 0x500u) return false;
    if (!resources.cpu.prepare(*ap, stack_ops)) return false;
    if (!resources.cpu.prepare_descriptors() || !resources.exception_idt.prepare(terminal)) return false;
    context = {StartupContextMagic, StartupContextVersion,
        static_cast<uint32_t>(root), ap->logical_id, ap->apic_id,
        (efer_low >> 11) & 1u, resources.cpu.kernel_stack_top(), entry,
        reinterpret_cast<uintptr_t>(&resources),
        static_cast<uint32_t>(StartupStage::Armed), UINT32_MAX, 0};
    return valid_context(context, bsp->apic_id);
}

// Preparation-only acceptance: copy and verify an actual assembled image
// and AP context, then restore the loader page and reclaim private stacks.
// No address is published to an AP. No APIC ICR write is permitted here.
inline Result test(bool authorized) {
    if (!authorized || attempted) return Result::Denied;
    attempted = true;
    const auto before = Memory::PhysicalMemory::stats();
    const uintptr_t blob_start = reinterpret_cast<uintptr_t>(ap_trampoline_blob_start);
    const uintptr_t blob_end = reinterpret_cast<uintptr_t>(ap_trampoline_blob_end);
    if (blob_end <= blob_start || blob_end - blob_start != StartupContextOffset) return Result::Failed;
    StartupContext context{};
    bool ok = prepare_context(context, resources);
    bool page_touched = false;
    if (ok) {
        const auto page = BootMemoryProbe::inspect(StartupPageAddress, FixturePage::acquire_loaded_page);
        ok = page.result == BootMemoryProbe::Result::CandidateFound &&
            FixturePage::dedicated_claim.state() == ClaimState::Claimed;
    }
    if (ok) {
        volatile uint8_t* page = reinterpret_cast<volatile uint8_t*>(uintptr_t(StartupPageAddress));
        page_touched = true;
        for (uint32_t i = 0; i < StartupPageSize; ++i) page[i] = 0;
        for (uint32_t i = 0; i < StartupContextOffset; ++i) page[i] = ap_trampoline_blob_start[i];
        const auto* bytes = reinterpret_cast<const uint8_t*>(&context);
        // Keep the actual in-memory handshake unarmed during this test.
        context.stage = static_cast<uint32_t>(StartupStage::Empty);
        for (uint32_t i = 0; i < sizeof(context); ++i) page[StartupContextOffset + i] = bytes[i];
        asm volatile("" ::: "memory");
        for (uint32_t i = 0; i < StartupContextOffset; ++i)
            if (page[i] != ap_trampoline_blob_start[i]) ok = false;
        for (uint32_t i = 0; i < sizeof(context); ++i)
            if (page[StartupContextOffset + i] != bytes[i]) ok = false;
        for (uint32_t i = StartupContextOffset + sizeof(context); i < StartupPageSize; ++i)
            if (page[i] != 0) ok = false;
    }
    bool page_restored = true;
    if (page_touched) {
        auto* page = reinterpret_cast<volatile uint8_t*>(uintptr_t(StartupPageAddress));
        for (uint32_t i = 0; i < StartupPageSize; ++i) page[i] = FixturePage::expected_byte(i);
        asm volatile("" ::: "memory");
        page_restored = FixturePage::verify_loader_payload();
    }
    if (FixturePage::dedicated_claim.state() == ClaimState::Claimed) {
        if (!page_restored || !FixturePage::dedicated_claim.release_unpublished()) {
            FixturePage::dedicated_claim.quarantine();
            ok = false;
        }
    }
    if (!resources.cpu.release_unstarted(stack_ops)) ok = false;
    const auto after = Memory::PhysicalMemory::stats();
    if (after.free_pages != before.free_pages || after.reserved_pages != before.reserved_pages ||
        after.allocated_pages != before.allocated_pages || after.total_pages != before.total_pages) ok = false;
    return ok && page_restored ? Result::Passed : Result::Failed;
}

}
#endif
