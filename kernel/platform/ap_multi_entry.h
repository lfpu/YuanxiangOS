#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_ENTRY_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_ENTRY_H

#if !defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#error Multi-AP execution entry is acceptance-only
#endif

#include "ap_startup_prepare.h"
#include "ap_startup_slots.h"
#if defined(YUANXIANGOS_SMP_FIXTURE)
#include "smp_sync_worker.h"
#include "smp_runtime_ipi.h"
#endif

namespace YuanxiangOS::Platform::ApStartup::MultiEntry {

// Permanent, independent launch resources. Never use preparation-test
// descriptors here: those objects are single-use and have been retired.
inline Preparation::LaunchResources resources[SlotCount]{};

inline StartupContext* context(uint32_t id) {
    if (!id || id > SlotCount) return nullptr;
    return reinterpret_cast<StartupContext*>(uintptr_t(SlotBase + (id - 1) * SlotBytes + StartupContextOffset));
}

// This function runs on the AP. It must not access BSP allocators,
// topology state, logging, device drivers or the shared scheduler.
[[noreturn]] inline void enter(StartupContext* incoming) {
    const uintptr_t address = reinterpret_cast<uintptr_t>(incoming);
    constexpr uintptr_t first = SlotBase + StartupContextOffset;
    if (address < first || address >= SlotEnd || (address - first) % SlotBytes)
        Preparation::park();
    const uint32_t index = static_cast<uint32_t>((address - first) / SlotBytes);
    if (index >= SlotCount) Preparation::park();
    auto& resource = resources[index];
    auto& ctx = *incoming;
    if (load_stage(ctx) != static_cast<uint32_t>(StartupStage::EnteredLongMode) ||
        ctx.magic != StartupContextMagic || ctx.version != StartupContextVersion ||
        ctx.logical_id != index + 1 || ctx.logical_id != resource.cpu.logical_id() ||
        ctx.apic_id != resource.cpu.apic_id() || ctx.observed_apic_id != ctx.apic_id ||
        ctx.resource != reinterpret_cast<uintptr_t>(&resource) ||
        ctx.stack_top != resource.cpu.kernel_stack_top() ||
        ctx.entry != reinterpret_cast<uintptr_t>(&enter) ||
        resource.cpu.state() != CpuRuntime::ResourceState::Published ||
        !resource.cpu.descriptors().prepared() || !resource.exception_idt.prepared()) {
        publish_stage(ctx, StartupStage::Failed);
        Preparation::park();
    }
    ap_activate_private_descriptors64(&resource.cpu.descriptors().pointer(),
                                      &resource.exception_idt.pointer());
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
    const auto& expected_gdt = resource.cpu.descriptors().pointer();
    const auto& expected_idt = resource.exception_idt.pointer();
    const volatile uint64_t* gdt = resource.cpu.descriptors().table();
    if (gdtr.base != expected_gdt.base || gdtr.limit != expected_gdt.limit ||
        idtr.base != expected_idt.base || idtr.limit != expected_idt.limit ||
        tr != 0x28 || cs != 0x08 || ss != 0x10 || cr3 != ctx.cr3 ||
        (flags & (1ULL << 9)) || rsp < resource.cpu.base() || rsp >= ctx.stack_top ||
        ((gdt[5] >> 40) & 0xffu) != 0x8bu) {
        publish_stage(ctx, StartupStage::Failed);
        Preparation::park();
    }
    publish_stage(ctx, StartupStage::PrivateDescriptorsActive);
    publish_stage(ctx, StartupStage::Parked);
#if defined(YUANXIANGOS_SMP_FIXTURE)
    // In the SMP fixture the startup handshake is only a descriptor-ready
    // acknowledgment. An independent work gate controls actual execution.
    // The AP never becomes scheduler-online and retains IF=0.
    SmpFixture::wait_and_execute(index + 1,
        {resource.cpu.base(), resource.cpu.kernel_stack_top()}, resource.cpu);
    if (SmpFixture::gate.state() == SmpFixture::WorkState::Running ||
        SmpFixture::gate.state() == SmpFixture::WorkState::Completed) {
        if (SmpFixture::gate.completed() & (1u << (index + 1)))
            SmpFixture::IpiAcceptance::receive_until_stopped(index + 1);
    }
#endif
    Preparation::park();
}

}
#endif
