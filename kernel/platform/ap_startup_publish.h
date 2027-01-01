#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_PUBLISH_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_PUBLISH_H

#if !defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
#error AP startup publication is restricted to the acceptance kernel
#endif

#include <new>
#include "ap_startup_prepare.h"

namespace YuanxiangOS::Platform::ApStartup::Publication {

inline bool attempted = false;
inline bool published = false;
inline bool delivery_attempted = false;

inline StartupContext* context() {
    return reinterpret_cast<StartupContext*>(uintptr_t(StartupPageAddress + StartupContextOffset));
}

inline void quarantine() {
    FixturePage::dedicated_claim.quarantine();
    Preparation::launch_resources.cpu.quarantine();
}

// This function must be called only by the BSP before SMP scheduling.
// Once publication begins, neither the page nor stacks may be reclaimed.
inline bool prepare_and_publish(bool authorized) {
    if (!authorized || attempted || !Preparation::attempted ||
        FixturePage::dedicated_claim.state() != ClaimState::Empty ||
        !FixturePage::verify_loader_payload()) return false;
    attempted = true;
    auto& resource = Preparation::launch_resources;
    StartupContext initial{};
    const uintptr_t begin = reinterpret_cast<uintptr_t>(ap_trampoline_blob_start);
    const uintptr_t end = reinterpret_cast<uintptr_t>(ap_trampoline_blob_end);
    if (end <= begin || end - begin != StartupContextOffset) return false;
    if (!Preparation::prepare_context(initial, resource)) {
        resource.cpu.release_unstarted(Preparation::stack_ops);
        return false;
    }
    const auto page = BootMemoryProbe::inspect(StartupPageAddress, FixturePage::acquire_loaded_page);
    if (page.result != BootMemoryProbe::Result::CandidateFound ||
        FixturePage::dedicated_claim.state() != ClaimState::Claimed) {
        resource.cpu.release_unstarted(Preparation::stack_ops);
        return false;
    }
    auto* destination = reinterpret_cast<volatile uint8_t*>(uintptr_t(StartupPageAddress));
    // Keep the image unarmed until BOTH resource owners are published.
    initial.stage = static_cast<uint32_t>(StartupStage::Empty);
    for (uint32_t i = 0; i < StartupPageSize; ++i) destination[i] = 0;
    for (uint32_t i = 0; i < StartupContextOffset; ++i) destination[i] = ap_trampoline_blob_start[i];
    ::new (static_cast<void*>(context())) StartupContext(initial);
    asm volatile("" ::: "memory");
    bool ok = true;
    for (uint32_t i = 0; i < StartupContextOffset; ++i)
        if (destination[i] != ap_trampoline_blob_start[i]) ok = false;
    const auto* expected = reinterpret_cast<const uint8_t*>(&initial);
    for (uint32_t i = 0; i < sizeof(initial); ++i)
        if (destination[StartupContextOffset + i] != expected[i]) ok = false;
    for (uint32_t i = StartupContextOffset + sizeof(initial); i < StartupPageSize; ++i)
        if (destination[i] != 0) ok = false;
    if (!ok) {
        quarantine();
        return false;
    }
    if (!resource.cpu.publish() || !FixturePage::dedicated_claim.publish()) {
        quarantine();
        return false;
    }
    published = true;
    publish_stage(*context(), StartupStage::Armed);
    return true;
}

inline bool ready() {
    return published && FixturePage::dedicated_claim.state() == ClaimState::Published &&
        Preparation::launch_resources.cpu.state() == CpuRuntime::ResourceState::Published &&
        FixturePage::dedicated_claim.address() == StartupPageAddress &&
        FixturePage::dedicated_claim.vector() == 0x70;
}

}
#endif
