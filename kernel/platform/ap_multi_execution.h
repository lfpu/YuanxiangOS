#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_EXECUTION_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_EXECUTION_H

#if !defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#error Multi-AP execution is acceptance-only
#endif

#include "ap_multi_publication.h"
#include "ap_startup_sequence.h"
#include "apic_irq.h"
#include "clock.h"

namespace YuanxiangOS::Platform::ApStartup::MultiExecution {

inline uint32_t active_id = 0;
inline bool attempted = false;
inline uint32_t timeout_target = 0;
inline bool timeout_sipi_withheld = false;
inline uint64_t timeout_elapsed_ticks = 0;
inline SequenceResult last_sequence_result = SequenceResult::Rejected;

inline uint32_t stage() {
    const auto* ctx = MultiEntry::context(active_id);
    return ctx ? load_stage(*ctx) : 0;
}

inline bool send(Ipi::Kind kind) {
    if (!MultiPublication::ready(active_id) ||
        stage() != static_cast<uint32_t>(StartupStage::Armed)) return false;
    if (kind != Ipi::Kind::Init && kind != Ipi::Kind::Sipi) return false;
    const auto* slot = MultiMemoryProbe::claims.slot(active_id);
    const bool startup = kind == Ipi::Kind::Sipi;
    if (startup && active_id == timeout_target) {
        if (timeout_sipi_withheld) return false;
        timeout_sipi_withheld = true;
        MultiLoaderProbe::log("[AP-MULTI-TIMEOUT] SIPI WITHHELD BY FIXTURE\r\n");
        return true;
    }
    if (!ApicIrq::send_multi_startup_message(active_id, slot->apic_id, startup, true)) return false;
    MultiLoaderProbe::log(startup ? "[AP-MULTI-EXECUTE] SIPI SENT\r\n" :
                                   "[AP-MULTI-EXECUTE] INIT SENT\r\n");
    return true;
}

inline bool delay(uint32_t ticks) {
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t i = 0; i < Ipi::PollLimit; ++i) {
        if (stage() == static_cast<uint32_t>(StartupStage::Failed)) return false;
        if (Ipi::elapsed(start, ApicIrq::delivered(0), ticks)) return true;
        asm volatile("pause" ::: "memory");
    }
    return false;
}

inline bool wait_parked(uint32_t ticks) {
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t i = 0; i < Ipi::PollLimit; ++i) {
        const uint32_t observed = stage();
        if (observed == static_cast<uint32_t>(StartupStage::Parked)) return true;
        if (observed == static_cast<uint32_t>(StartupStage::Failed)) return false;
        const uint64_t now = ApicIrq::delivered(0);
        if (Ipi::elapsed(start, now, ticks)) {
            if (active_id == timeout_target) timeout_elapsed_ticks = now - start;
            return false;
        }
        asm volatile("pause" ::: "memory");
    }
    return false;
}

inline bool start_one(uint32_t id) {
    if (active_id || !MultiPublication::arm(id)) return false;
    active_id = id;
    const auto* slot = MultiMemoryProbe::claims.slot(id);
    const StartupOperations operations{send, delay, wait_parked, stage};
    const auto result = run_sequence(operations, MultiPublication::ready(id));
    last_sequence_result = result;
    const auto* ctx = MultiEntry::context(id);
    const bool handshake = ctx && slot && result == SequenceResult::Parked &&
        load_stage(*ctx) == static_cast<uint32_t>(StartupStage::Parked) &&
        ctx->logical_id == id && ctx->observed_apic_id == slot->apic_id;
    active_id = 0;
    if (!handshake) {
        // Never modify or reclaim published AP-visible metadata. A late
        // processor may still execute its private startup context.
        const bool cpu_recorded = CpuTopology::mark_ap_startup_uncertain(id, slot->apic_id);
        const bool slot_recorded = MultiMemoryProbe::claims.mark_uncertain(id, slot->apic_id);
        MultiLoaderProbe::log(cpu_recorded && slot_recorded ?
            "[AP-MULTI-EXECUTE] STARTUP UNCERTAIN; RESOURCES RETAINED\r\n" :
            "[AP-MULTI-EXECUTE] STATE RECORD FAILED; RESOURCES RETAINED\r\n");
        return false;
    }
    if (!CpuTopology::confirm_ap_parked(id, slot->apic_id) ||
        !MultiMemoryProbe::claims.confirm_parked(id, slot->apic_id)) {
        MultiLoaderProbe::log("[AP-MULTI-EXECUTE] STATE RECORD FAILED; RESOURCES RETAINED\r\n");
        return false;
    }
    char message[] = "[AP-MULTI-EXECUTE] SLOT=0 PRIVATE DESCRIPTORS ACTIVE; AP PARKED\r\n";
    message[sizeof("[AP-MULTI-EXECUTE] SLOT=") - 1] = static_cast<char>('0' + id);
    MultiLoaderProbe::log(message);
    return true;
}


enum class Result : uint8_t { Denied, NoAuxiliaryCpu, Parked, Failed, TimeoutVerified };

// BSP-only execution after APIC/PIT verification. Stop at the first
// uncertain startup and retain every published resource for this boot.
inline Result run(bool authorized, bool context_verified, bool inject_timeout = false) {
    if (!authorized || !context_verified || attempted || active_id ||
        Boot::state().firmware_bits != 0 || Boot::state().boot_services_active ||
        !ApicIrq::active() || !ApicIrq::enabled(0) || !Clock::ready()) return Result::Denied;
    uint64_t flags = 0;
    asm volatile("pushfq; popq %0" : "=r"(flags));
    if (!(flags & (1ULL << 9))) return Result::Denied;
    attempted = true;
    const auto& table = CpuTopology::runtime_table();
    if (!table.initialized() || table.online_count() != 1 || !table.count() ||
        table.count() > CpuRuntime::MaxRuntimeCpus || table.parked_count() ||
        table.startup_uncertain_count()) return Result::Failed;
    const uint32_t count = table.count() - 1;
    if (!count) return Result::NoAuxiliaryCpu;
    if (count != MultiMemoryProbe::claims.count()) return Result::Failed;
    timeout_target = inject_timeout ? (count >= 2 ? 2u : 1u) : 0;
    const auto before = Memory::PhysicalMemory::stats();
    if (!MultiPublication::prepare(true, context_verified)) {
        MultiLoaderProbe::log("[AP-MULTI-EXECUTE] RESOURCE PREPARATION FAILED\r\n");
        return Result::Failed;
    }
    if (!MultiPublication::publish_all()) {
        if (!MultiPublication::publication_started) MultiPublication::rollback();
        MultiLoaderProbe::log("[AP-MULTI-EXECUTE] PUBLICATION FAILED\r\n");
        return Result::Failed;
    }
    MultiLoaderProbe::log("[AP-MULTI-EXECUTE] STARTUP RESOURCES PUBLISHED\r\n");
    for (uint32_t id = 1; id <= count; ++id) {
        if (!start_one(id)) {
            if (!inject_timeout || id != timeout_target || !timeout_sipi_withheld ||
                last_sequence_result != SequenceResult::HandshakeFailed ||
                timeout_elapsed_ticks < Ipi::HandshakeTimeoutTicks || active_id != 0)
                return Result::Failed;

            const auto after = Memory::PhysicalMemory::stats();
            const uint32_t pages = count * CpuRuntime::PrivateStackPages;
            if (after.allocated_pages != before.allocated_pages + pages ||
                after.free_pages + pages != before.free_pages ||
                after.reserved_pages != before.reserved_pages || after.total_pages != before.total_pages ||
                table.online_count() != 1 || table.started_count() != id ||
                table.parked_count() != id - 1 || table.startup_uncertain_count() != 1 ||
                Memory::VirtualMemory::translate(Memory::VirtualMemory::kernel_directory(), 0).present ||
                MultiPublication::rollback()) return Result::Failed;

            for (uint32_t other = 1; other <= count; ++other) {
                const auto* ctx = MultiEntry::context(other);
                const auto* claim = MultiMemoryProbe::claims.get(other);
                const auto* slot = MultiMemoryProbe::claims.slot(other);
                const auto* cpu = table.get(other);
                auto& resource = MultiEntry::resources[other - 1].cpu;
                if (!ctx || !claim || !slot || !cpu ||
                    claim->state() != ClaimState::Published || claim->address() != slot->address ||
                    claim->vector() != slot->vector ||
                    resource.state() != CpuRuntime::ResourceState::Published || !resource.base() ||
                    resource.logical_id() != other || resource.apic_id() != slot->apic_id ||
                    ctx->magic != StartupContextMagic || ctx->version != StartupContextVersion ||
                    ctx->logical_id != other || ctx->apic_id != slot->apic_id ||
                    ctx->resource != reinterpret_cast<uintptr_t>(&MultiEntry::resources[other - 1]) ||
                    ctx->stack_top != resource.kernel_stack_top() ||
                    ctx->entry != reinterpret_cast<uintptr_t>(&MultiEntry::enter)) return Result::Failed;
                if (MultiMemoryProbe::claims.release_unpublished(other, slot->apic_id, true) ||
                    resource.release_unstarted(Preparation::stack_ops)) return Result::Failed;
                if (other < id) {
                    if (slot->state != SlotState::Parked || cpu->state != CpuRuntime::State::Parked ||
                        load_stage(*ctx) != static_cast<uint32_t>(StartupStage::Parked) ||
                        ctx->observed_apic_id != slot->apic_id) return Result::Failed;
                } else if (other == id) {
                    if (slot->state != SlotState::Uncertain || cpu->state != CpuRuntime::State::StartupUncertain ||
                        load_stage(*ctx) != static_cast<uint32_t>(StartupStage::Armed) ||
                        ctx->observed_apic_id != UINT32_MAX) return Result::Failed;
                } else {
                    if (slot->state != SlotState::Published || cpu->state != CpuRuntime::State::Discovered ||
                        load_stage(*ctx) != static_cast<uint32_t>(StartupStage::Empty) ||
                        ctx->observed_apic_id != UINT32_MAX) return Result::Failed;
                }
            }
            for (uint32_t index = count; index < SlotCount; ++index)
                if (!MultiMemoryProbe::valid_payload(index)) return Result::Failed;
            MultiLoaderProbe::log("[AP-MULTI-TIMEOUT] REAL PIT DEADLINE PASS; ALL PUBLISHED RESOURCES RETAINED\r\n");
            MultiLoaderProbe::log("[AP-MULTI-TIMEOUT] PREVIOUS APS PARKED; LATER APS UNARMED; BSP SCHEDULER RETAINED\r\n");
            return Result::TimeoutVerified;
        }
        // Previously parked contexts must remain intact, and future APs
        // must remain unarmed until their own startup sequence begins.
        for (uint32_t other = 1; other <= count; ++other) {
            const auto* ctx = MultiEntry::context(other);
            const auto* claim = MultiMemoryProbe::claims.get(other);
            const auto* slot = MultiMemoryProbe::claims.slot(other);
            const auto* cpu = table.get(other);
            const auto& resource = MultiEntry::resources[other - 1].cpu;
            if (!ctx || !claim || !slot || !cpu ||
                claim->state() != ClaimState::Published ||
                resource.state() != CpuRuntime::ResourceState::Published ||
                resource.logical_id() != other || resource.apic_id() != slot->apic_id ||
                ctx->resource != reinterpret_cast<uintptr_t>(&MultiEntry::resources[other - 1]) ||
                ctx->logical_id != other || ctx->apic_id != slot->apic_id ||
                ctx->stack_top != resource.kernel_stack_top()) return Result::Failed;
            if (other <= id) {
                if (slot->state != SlotState::Parked || cpu->state != CpuRuntime::State::Parked ||
                    load_stage(*ctx) != static_cast<uint32_t>(StartupStage::Parked) ||
                    ctx->observed_apic_id != slot->apic_id) return Result::Failed;
            } else {
                if (slot->state != SlotState::Published || cpu->state != CpuRuntime::State::Discovered ||
                    load_stage(*ctx) != static_cast<uint32_t>(StartupStage::Empty) ||
                    ctx->observed_apic_id != UINT32_MAX) return Result::Failed;
            }
        }
    }
    const auto after = Memory::PhysicalMemory::stats();
    const uint32_t pages = count * CpuRuntime::PrivateStackPages;
    if (after.allocated_pages != before.allocated_pages + pages ||
        after.free_pages + pages != before.free_pages ||
        after.reserved_pages != before.reserved_pages || after.total_pages != before.total_pages ||
        table.started_count() != count + 1 || table.parked_count() != count ||
        table.startup_uncertain_count() != 0 || table.online_count() != 1 ||
        Memory::VirtualMemory::translate(Memory::VirtualMemory::kernel_directory(), 0).present)
        return Result::Failed;
    for (uint32_t index = count; index < SlotCount; ++index)
        if (!MultiMemoryProbe::valid_payload(index)) return Result::Failed;
    if (inject_timeout) return Result::Failed;
    MultiLoaderProbe::log("[AP-MULTI-EXECUTE] ALL PRIVATE RESOURCES RETAINED; SCHEDULABLE BSP ONLY\r\n");
    return Result::Parked;
}
}
#endif
