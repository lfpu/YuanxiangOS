#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_PUBLICATION_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_PUBLICATION_H

#if !defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#error Multi-AP publication is acceptance-only
#endif

#include <new>
#include "ap_multi_context_probe.h"
#include "ap_multi_entry.h"

namespace YuanxiangOS::Platform::ApStartup::MultiPublication {

inline StartupContext contexts[SlotCount]{};
inline bool attempted = false;
inline bool prepared = false;
inline bool publication_started = false;
inline uint32_t touched = 0;

// Rollback is permitted only before the first publication attempt.
inline bool rollback() {
    if (publication_started) return false;
    bool ok = true;
    for (uint32_t id = 1; id <= touched; ++id)
        MultiContextProbe::restore_context(id);
    if (!MultiMemoryProbe::release_all()) ok = false;
    for (uint32_t id = MultiMemoryProbe::claims.count(); id > 0; --id) {
        auto& resource = MultiEntry::resources[id - 1].cpu;
        const auto* claim = MultiMemoryProbe::claims.get(id);
        if (!claim || claim->state() != ClaimState::Empty) {
            resource.quarantine();
            ok = false;
        } else if (!resource.release_unstarted(Preparation::stack_ops)) {
            ok = false;
        }
    }
    prepared = false;
    return ok && MultiMemoryProbe::all_payloads_valid();
}

inline bool prepare(bool authorized, bool context_verified) {
    if (!authorized || !context_verified || attempted ||
        Boot::state().firmware_bits != 0 || Boot::state().boot_services_active ||
        CpuTopology::runtime_table().online_count() != 1) return false;
    attempted = true;
    const uint32_t count = MultiMemoryProbe::claims.count();
    if (!count || count > SlotCount || !MultiImages::valid() ||
        !MultiMemoryProbe::all_payloads_valid()) return false;
    const auto before = Memory::PhysicalMemory::stats();
    bool ok = MultiMemoryProbe::acquire_all();
    if (ok) {
        for (uint32_t id = 1; id <= count; ++id) {
            if (!MultiContextProbe::prepare_one(id, MultiEntry::resources, contexts, MultiEntry::enter)) {
                ok = false;
                break;
            }
        }
    }
    if (ok) ok = MultiContextProbe::distinct_resources(count, MultiEntry::resources, contexts);
    if (ok) {
        const auto after = Memory::PhysicalMemory::stats();
        const uint32_t pages = count * CpuRuntime::PrivateStackPages;
        ok = after.allocated_pages == before.allocated_pages + pages &&
            after.free_pages + pages == before.free_pages &&
            after.reserved_pages == before.reserved_pages && after.total_pages == before.total_pages;
    }
    if (ok) {
        for (uint32_t id = 1; id <= count; ++id) {
            if (!MultiContextProbe::write_context(id, contexts)) { ok = false; break; }
            ++touched;
            ::new (static_cast<void*>(MultiEntry::context(id))) StartupContext(contexts[id - 1]);
        }
    }
    if (ok) {
        for (uint32_t id = 1; id <= count; ++id)
            if (!MultiContextProbe::verify_context(id, contexts)) ok = false;
        for (uint32_t index = count; index < SlotCount; ++index)
            if (!MultiMemoryProbe::valid_payload(index)) ok = false;
    }
    if (!ok) {
        rollback();
        return false;
    }
    prepared = true;
    return true;
}


// Validate every resource before crossing the irreversible boundary.
// Once publication begins, retain the complete launch resource set for
// this boot, even if a later publication or IPI delivery fails.
inline bool publish_all() {
    if (!prepared || publication_started) return false;
    const uint32_t count = MultiMemoryProbe::claims.count();
    if (!count || touched != count ||
        !MultiContextProbe::distinct_resources(count, MultiEntry::resources, contexts)) return false;
    for (uint32_t id = 1; id <= count; ++id) {
        const auto* slot = MultiMemoryProbe::claims.slot(id);
        const auto* claim = MultiMemoryProbe::claims.get(id);
        const auto& resource = MultiEntry::resources[id - 1].cpu;
        if (!slot || !claim || slot->state != SlotState::Planned ||
            claim->state() != ClaimState::Claimed || claim->address() != slot->address ||
            claim->vector() != slot->vector || resource.state() != CpuRuntime::ResourceState::Prepared ||
            resource.logical_id() != id || resource.apic_id() != slot->apic_id ||
            !MultiContextProbe::verify_context(id, contexts) ||
            load_stage(*MultiEntry::context(id)) != static_cast<uint32_t>(StartupStage::Empty)) return false;
    }
    publication_started = true;
    for (uint32_t id = 1; id <= count; ++id) {
        const auto* slot = MultiMemoryProbe::claims.slot(id);
        if (!MultiEntry::resources[id - 1].cpu.publish() ||
            !MultiMemoryProbe::claims.publish(id, slot->apic_id)) return false;
    }
    return true;
}

inline bool ready(uint32_t id) {
    if (!publication_started || !prepared || !id || id > MultiMemoryProbe::claims.count()) return false;
    const auto* slot = MultiMemoryProbe::claims.slot(id);
    const auto* claim = MultiMemoryProbe::claims.get(id);
    const auto& resource = MultiEntry::resources[id - 1];
    const auto* ctx = MultiEntry::context(id);
    return slot && claim && ctx && slot->state == SlotState::Published &&
        claim->state() == ClaimState::Published && claim->address() == slot->address &&
        claim->vector() == slot->vector && resource.cpu.state() == CpuRuntime::ResourceState::Published &&
        resource.cpu.logical_id() == id && resource.cpu.apic_id() == slot->apic_id &&
        ctx->logical_id == id && ctx->apic_id == slot->apic_id &&
        ctx->resource == reinterpret_cast<uintptr_t>(&resource) &&
        ctx->stack_top == resource.cpu.kernel_stack_top();
}

// Arm only the next selected AP. Other published contexts stay Empty.
inline bool arm(uint32_t id) {
    if (!ready(id)) return false;
    auto* ctx = MultiEntry::context(id);
    if (!ctx || load_stage(*ctx) != static_cast<uint32_t>(StartupStage::Empty) ||
        !MultiContextProbe::verify_context(id, contexts)) return false;
    for (uint32_t other = 1; other <= MultiMemoryProbe::claims.count(); ++other) {
        const auto* cpu = CpuTopology::runtime_table().get(other);
        if (!cpu || (other != id && cpu->state == CpuRuntime::State::StartupPending)) return false;
    }
    const auto* slot = MultiMemoryProbe::claims.slot(id);
    if (!CpuTopology::begin_ap_startup(id, slot->apic_id)) return false;
    publish_stage(*ctx, StartupStage::Armed);
    return true;
}
}
#endif
