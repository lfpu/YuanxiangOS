#ifndef YUANXIANGOS_PLATFORM_SMP_RUNTIME_IPI_H
#define YUANXIANGOS_PLATFORM_SMP_RUNTIME_IPI_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error SMP runtime IPI acceptance is fixture-only
#endif

#include "smp_sync_worker.h"
#include "smp_tlb_fixture.h"
#include "smp_local_apic.h"
#include "runtime_ipi_mailbox.h"
#include "apic_probe.h"
#include "apic_irq.h"
#include "../arch/x86/ap_runtime_idt64.h"
#include "../memory/virtual_memory.h"

extern "C" void ap_terminal_exception64();
extern "C" void ap_runtime_probe_entry64();
extern "C" void ap_runtime_tlb_entry64();
extern "C" void ap_runtime_spurious_entry64();

namespace YuanxiangOS::Platform::SmpFixture::IpiAcceptance {

constexpr uint32_t ProbeRounds = 16;
constexpr uint64_t DeadlineTicks = 100;

enum class Phase : uint32_t { Uninitialized, Waiting, Running, Stopping, Aborted };
inline Sync::AtomicU32 phase_value;
inline Sync::AtomicU32 ready_mask;
inline Sync::AtomicU32 stopped_mask;
inline Sync::AtomicU32 failure_mask;
inline Sync::AtomicU32 tlb_checkpoint;
inline Sync::AtomicU32 tlb_sender_error;
inline Sync::AtomicU32 receiver_error[CpuRuntime::MaxRuntimeCpus];
inline Sync::AtomicU32 received[CpuRuntime::MaxRuntimeCpus];
inline RuntimeIpi::Mailbox mailboxes[CpuRuntime::MaxRuntimeCpus];
inline X86::ApRuntimeIdt64 tables[CpuRuntime::MaxRuntimeCpus];
inline uintptr_t local_base = 0;
inline uintptr_t directory = 0;
inline uint32_t target_mask = 0;
inline bool timeout_requested = false;
inline bool timeout_verified = false;
inline uint32_t withheld_target = 0;
inline uint64_t timeout_elapsed = 0;

inline Phase phase() noexcept {
    return static_cast<Phase>(phase_value.load_acquire());
}

inline void abort() noexcept {
    phase_value.store_release(static_cast<uint32_t>(Phase::Aborted));
}

inline void fail(uint32_t id) noexcept {
    if (id < CpuRuntime::MaxRuntimeCpus)
        failure_mask.fetch_or_acq_rel(1u << id);
    abort();
}

// BSP only, before any AP startup. All resources remain allocated for
// this boot, even if startup, intermediate work or IPI delivery fails.
inline bool prepare(uint32_t count, bool inject_timeout = false) noexcept {
    if (phase() != Phase::Uninitialized || !count || count > CpuRuntime::MaxRuntimeCpus ||
        (inject_timeout && count < 2)) return false;
    timeout_requested = inject_timeout;
    withheld_target = inject_timeout ? count - 1 : 0;
    const auto* local = ApicProbe::local();
    if (!local || !local->hardware_enabled || !ApicIrq::active()) return false;
    const uintptr_t base = static_cast<uintptr_t>(local->physical_address);
    const uintptr_t root = Memory::VirtualMemory::kernel_directory();
    if (read_directory() != root || !Memory::VirtualMemory::mmio_mapping(base)) return false;
    const auto mapping = Memory::VirtualMemory::translate(root, base);
    if (!mapping.present || !mapping.writable || mapping.user || mapping.physical != base) return false;
    if (!LocalApic(base).valid(local->id)) return false;
    const uintptr_t handlers[] = {
        reinterpret_cast<uintptr_t>(&ap_terminal_exception64),
        reinterpret_cast<uintptr_t>(&ap_runtime_probe_entry64),
        reinterpret_cast<uintptr_t>(&ap_runtime_tlb_entry64),
        reinterpret_cast<uintptr_t>(&ap_runtime_spurious_entry64)
    };
    for (uintptr_t handler : handlers)
        if (!Memory::VirtualMemory::supervisor_executable(root, handler)) return false;
    for (uint32_t id = 1; id < count; ++id) {
        if (!tables[id].prepare(handlers[0], handlers[1], handlers[2], handlers[3])) return false;
    }
    local_base = base;
    directory = root;
    target_mask = ((1u << count) - 1u) & ~1u;
    phase_value.store_release(static_cast<uint32_t>(Phase::Waiting));
    return true;
}

// AP-only interrupt entry. No allocator, shared lock, serial logging,
// scheduler, or ordinary device callback is permitted in this path.
inline void dispatch(uint32_t vector) noexcept {
    auto* context = CpuLocal::current(local_storage);
    CpuLocal::ContextSnapshot snapshot{};
    if (!context || !context->snapshot(snapshot) || !snapshot.logical_id ||
        snapshot.logical_id >= CpuRuntime::MaxRuntimeCpus) {
        abort();
        return;
    }
    const uint32_t id = snapshot.logical_id;
    LocalApic apic(local_base);
    if (!RuntimeIpi::valid_vector(vector) || !apic.in_service(vector)) {
        receiver_error[id].store_release(7);
        fail(id);
        return;
    }
    RuntimeIpi::Request request{};
    bool valid = (ready_mask.load_acquire() & (1u << id)) &&
        phase() == Phase::Running && !(read_flags() & InterruptFlag) &&
        mailboxes[id].receive(vector, request);
    if (valid) {
        if (vector == RuntimeIpi::ProbeVector) {
            valid = read_directory() == directory && !request.directory && !request.address;
        } else if (vector == RuntimeIpi::TlbVector) {
            valid = request.generation == ProbeRounds + 1 &&
                TlbAcceptance::invalidate_local(id, request.directory, request.address);
        } else {
            valid = false;
        }
    }
    if (!apic.acknowledge(vector)) {
        receiver_error[id].store_release(3);
        fail(id);
        return;
    }
    if (!valid) {
        receiver_error[id].store_release(vector == RuntimeIpi::TlbVector ? 4 : 5);
        fail(id);
        return;
    }
    if (vector == RuntimeIpi::ProbeVector) received[id].fetch_add_relaxed(1);
    if (!mailboxes[id].acknowledge(vector, request.generation)) {
        receiver_error[id].store_release(6);
        fail(id);
    }
}

// AP only, after successful synchronization work. The previous terminal
// IDT remains active until the private runtime IDT is verified and loaded.
inline void receive_until_stopped(uint32_t id) noexcept {
    if (!id || id >= CpuRuntime::MaxRuntimeCpus) return;
    if (phase() == Phase::Aborted) return;
    if (phase() != Phase::Waiting || !(target_mask & (1u << id)) ||
        !tables[id].prepared() || (read_flags() & InterruptFlag)) {
        fail(id);
        return;
    }
    auto* context = CpuLocal::current(local_storage);
    CpuLocal::ContextSnapshot snapshot{};
    if (context != local_storage.slot(id) || !context || !context->snapshot(snapshot) ||
        snapshot.logical_id != id || read_directory() != directory) {
        fail(id);
        return;
    }
    LocalApic apic(local_base);
    if (!apic.prepare_receiver(snapshot.apic_id)) {
        fail(id);
        return;
    }
    const auto& pointer = tables[id].pointer();
    asm volatile("lidt %0" :: "m"(pointer) : "memory");
    X86::DescriptorTablePointer64 actual{};
    asm volatile("sidt %0" : "=m"(actual));
    if (actual.base != pointer.base || actual.limit != pointer.limit) {
        fail(id);
        return;
    }
    ready_mask.fetch_or_acq_rel(1u << id);
    bool entered = false;
    bool departed = false;
    asm volatile("sti" ::: "memory");
    for (;;) {
        const auto state = phase();
        if (state == Phase::Stopping || state == Phase::Aborted) break;
        const auto tlb_stage = TlbAcceptance::stage();
        if (tlb_stage == TlbAcceptance::Stage::Enter && !entered) {
            asm volatile("cli" ::: "memory");
            if (!TlbAcceptance::enter(id)) {
                receiver_error[id].store_release(1);
                fail(id);
                break;
            }
            entered = true;
            asm volatile("sti" ::: "memory");
        } else if (tlb_stage == TlbAcceptance::Stage::Leave && entered && !departed) {
            asm volatile("cli" ::: "memory");
            if (!TlbAcceptance::leave(id)) {
                receiver_error[id].store_release(2);
                fail(id);
                break;
            }
            departed = true;
            asm volatile("sti" ::: "memory");
        } else if (tlb_stage == TlbAcceptance::Stage::Aborted) {
            // BSP requested cancellation. Do not report a secondary AP
            // failure that would obscure the original failure reason.
            break;
        }
        Sync::cpu_relax();
    }
    asm volatile("cli" ::: "memory");
    if (phase() == Phase::Aborted || TlbAcceptance::stage() == TlbAcceptance::Stage::Aborted)
        TlbAcceptance::restore_after_failure();
    if (read_directory() != directory) {
        receiver_error[id].store_release(8);
        fail(id);
        return;
    }
    stopped_mask.fetch_or_acq_rel(1u << id);
}

inline bool wait_mask(const Sync::AtomicU32& mask, uint32_t expected) noexcept {
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t spin = 0; spin < WorkerPollLimit; ++spin) {
        if (failure_mask.load_acquire() || phase() == Phase::Aborted) return false;
        if (mask.load_acquire() == expected) return true;
        if (ApicIrq::delivered(0) - start >= DeadlineTicks) return false;
        Sync::cpu_relax();
    }
    return false;
}

// BSP only. Require an actual handler acknowledgment in addition to ICR
// delivery-idle. Failure permanently abandons all involved mailboxes.
inline bool send_probe(uint32_t id, uint32_t sender, uint32_t destination) noexcept {
    if (phase() != Phase::Running) return false;
    uint64_t generation = 0;
    auto& box = mailboxes[id];
    if (!box.publish(RuntimeIpi::ProbeVector, 0, 0, generation)) return false;
    LocalApic apic(local_base);
    if (!apic.send(sender, destination, id, RuntimeIpi::ProbeVector, ready_mask.load_acquire())) {
        box.abandon();
        return false;
    }
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t spin = 0; spin < WorkerPollLimit; ++spin) {
        if (failure_mask.load_acquire() || phase() != Phase::Running) break;
        if (box.completed(generation)) return true;
        if (ApicIrq::delivered(0) - start >= DeadlineTicks) break;
        Sync::cpu_relax();
    }
    box.abandon();
    return false;
}

// BSP only. Send a TLB request and require actual remote execution,
// EOI and the matching mailbox generation before recording completion.
inline bool send_tlb(uint32_t id, uint32_t sender, uint32_t destination) noexcept {
    if (phase() != Phase::Running ||
        TlbAcceptance::stage() != TlbAcceptance::Stage::Invalidate) return false;
    auto& box = mailboxes[id];
    uint64_t generation = 0;
    if (!box.publish(RuntimeIpi::TlbVector, TlbAcceptance::space.directory,
                     TlbAcceptance::Address, generation)) {
        tlb_sender_error.store_release(1);
        return false;
    }
    LocalApic apic(local_base);
    if (generation != ProbeRounds + 1) {
        tlb_sender_error.store_release(2);
        box.abandon();
        return false;
    }
    // Explicitly authorized negative test: publish the final request but
    // deliberately withhold delivery. Use the ordinary completion wait.
    const bool withhold = timeout_requested && id == withheld_target;
    if (!withhold && !apic.send(sender, destination, id, RuntimeIpi::TlbVector, ready_mask.load_acquire())) {
        tlb_sender_error.store_release(3);
        box.abandon();
        return false;
    }
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t spin = 0; spin < WorkerPollLimit; ++spin) {
        if (failure_mask.load_acquire() || phase() != Phase::Running) break;
        if (box.completed(generation)) {
            if (TlbAcceptance::record_completion(id)) return true;
            tlb_sender_error.store_release(4);
            return false;
        }
        if (ApicIrq::delivered(0) - start >= DeadlineTicks) break;
        Sync::cpu_relax();
    }
    if (withhold) timeout_elapsed = ApicIrq::delivered(0) - start;
    tlb_sender_error.store_release(5);
    box.abandon();
    return false;
}

inline bool run_tlb(const CpuRuntime::Table& table) noexcept {
    const auto* bsp = table.get(0);
    tlb_checkpoint.store_release(1);
    if (!bsp || !TlbAcceptance::prepare(directory, table.count())) return false;
    tlb_checkpoint.store_release(2);
    if (!TlbAcceptance::enter(0)) return false;
    tlb_checkpoint.store_release(3);
    if (!wait_mask(TlbAcceptance::entered_mask, target_mask | 1u)) return false;
    tlb_checkpoint.store_release(4);
    if (!TlbAcceptance::begin()) return false;
    tlb_checkpoint.store_release(5);
    if (!TlbAcceptance::invalidate_local(0, TlbAcceptance::space.directory, TlbAcceptance::Address) ||
        !TlbAcceptance::record_completion(0)) return false;
    tlb_checkpoint.store_release(6);
    for (uint32_t id = 1; id < table.count(); ++id) {
        const auto* target = table.get(id);
        if (!target || !send_tlb(id, bsp->apic_id, target->apic_id)) return false;
    }
    tlb_checkpoint.store_release(7);
    if (!TlbAcceptance::finish() || !TlbAcceptance::leave(0)) return false;
    tlb_checkpoint.store_release(8);
    if (!wait_mask(TlbAcceptance::departed_mask, target_mask | 1u)) return false;
    tlb_checkpoint.store_release(9);
    if (!TlbAcceptance::reclaim()) return false;
    tlb_checkpoint.store_release(10);
    return true;
}

// BSP only. An aborted phase alone is not proof of AP quiescence.
// Wait independently for each receiver to restore CR3 and disable IF.
inline bool wait_aborted_receivers() noexcept {
    const uint64_t start = ApicIrq::delivered(0);
    for (uint32_t spin = 0; spin < WorkerPollLimit; ++spin) {
        if (failure_mask.load_acquire()) return false;
        if (stopped_mask.load_acquire() == target_mask) return true;
        if (ApicIrq::delivered(0) - start >= DeadlineTicks) return false;
        Sync::cpu_relax();
    }
    return false;
}

inline bool verify_timeout_retention(const CpuRuntime::Table& table) noexcept {
    namespace Tlb = TlbAcceptance;
    if (!timeout_requested || table.count() < 2 || withheld_target != table.count() - 1 ||
        tlb_checkpoint.load_acquire() != 6 || tlb_sender_error.load_acquire() != 5 ||
        timeout_elapsed < DeadlineTicks || phase() != Phase::Aborted ||
        Tlb::stage() != Tlb::Stage::Aborted || !wait_aborted_receivers()) return false;
    const uint32_t missing = 1u << withheld_target;
    const uint32_t all = target_mask | 1u;
    if (failure_mask.load_acquire() || Tlb::entered_mask.load_acquire() != all ||
        Tlb::invalidated_mask.load_acquire() != (all & ~missing) ||
        Tlb::departed_mask.load_acquire() || read_directory() != directory) return false;
    for (uint32_t id = 1; id < table.count(); ++id) {
        const auto& box = mailboxes[id];
        if (receiver_error[id].load_acquire() || received[id].load_acquire() != ProbeRounds ||
            !box.abandoned() || box.published_generation() != ProbeRounds + 1 ||
            box.acknowledged_generation() != (id == withheld_target ? ProbeRounds : ProbeRounds + 1)) return false;
    }
    Memory::Smp::AddressSpaceActivity::Snapshot snapshot{};
    if (!Tlb::activity.snapshot(snapshot) || snapshot.directory != Tlb::space.directory ||
        snapshot.active != all || snapshot.pending != missing || !snapshot.invalidating ||
        snapshot.retired || snapshot.generation != Tlb::transaction.generation) return false;
    if (Tlb::activity.finish_invalidation(snapshot.generation) || Tlb::activity.retire()) return false;
    if (!Tlb::old_frame || !Tlb::new_frame || !Tlb::leaf_entry || !Tlb::space.directory) return false;
    // All CPUs physically restored CR3, but missing invalidation proof
    // must still prevent ordinary production VMM mutation and reclamation.
    uintptr_t released = 0;
    if (Memory::VirtualMemory::activate(Tlb::space) ||
        Memory::VirtualMemory::destroy(Tlb::space) ||
        Memory::VirtualMemory::unmap(Tlb::space, Tlb::Address, released) || released ||
        Memory::VirtualMemory::map(Tlb::space, Tlb::Address + Memory::PageSize, Tlb::old_frame, true)) return false;
    const auto mapping = Memory::VirtualMemory::translate(Tlb::space.directory, Tlb::Address);
    if (!mapping.present || !mapping.user || mapping.writable || mapping.physical != Tlb::new_frame) return false;
    if (*reinterpret_cast<const volatile uint64_t*>(Tlb::old_frame) != Tlb::OldValue ||
        *reinterpret_cast<const volatile uint64_t*>(Tlb::new_frame) != Tlb::NewValue) return false;
    const auto after = Memory::PhysicalMemory::stats();
    const auto& expected = Tlb::allocation_prepared;
    if (after.free_pages != expected.free_pages || after.allocated_pages != expected.allocated_pages ||
        after.total_pages != expected.total_pages || after.reserved_pages != expected.reserved_pages) return false;
    return true;
}

inline bool run(const CpuRuntime::Table& table) noexcept {
    if (phase() != Phase::Waiting || gate.state() != WorkState::Completed ||
        !(read_flags() & InterruptFlag) || !table.count() ||
        table.count() > CpuRuntime::MaxRuntimeCpus) return false;
    if (target_mask != (((1u << table.count()) - 1u) & ~1u)) return false;
    if (!wait_mask(ready_mask, target_mask)) {
        abort();
        return false;
    }
    phase_value.store_release(static_cast<uint32_t>(Phase::Running));
    const auto* bsp = table.get(0);
    bool ok = bsp != nullptr;
    for (uint32_t round = 0; ok && round < ProbeRounds; ++round) {
        for (uint32_t id = 1; id < table.count(); ++id) {
            const auto* target = table.get(id);
            if (!target || !send_probe(id, bsp->apic_id, target->apic_id)) {
                ok = false;
                break;
            }
        }
    }
    if (ok) {
        for (uint32_t id = 1; id < table.count(); ++id) {
            if (received[id].load_acquire() != ProbeRounds ||
                !mailboxes[id].completed(ProbeRounds)) ok = false;
        }
    }
    if (!ok || failure_mask.load_acquire()) {
        for (uint32_t id = 1; id < table.count(); ++id) mailboxes[id].abandon();
        abort();
        return false;
    }
    if (!run_tlb(table)) {
        TlbAcceptance::abort();
        for (uint32_t id = 1; id < table.count(); ++id) mailboxes[id].abandon();
        abort();
        if (timeout_requested) timeout_verified = verify_timeout_retention(table);
        // A verified negative test is distinct from successful shootdown.
        return false;
    }
    if (timeout_requested) {
        abort();
        return false;
    }
    phase_value.store_release(static_cast<uint32_t>(Phase::Stopping));
    if (!wait_mask(stopped_mask, target_mask)) {
        abort();
        return false;
    }
    return true;
}

}
#endif
