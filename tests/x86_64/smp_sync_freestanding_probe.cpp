#include "../../kernel/sync/atomic.h"
#include "../../kernel/sync/spinlock.h"
#include "../../kernel/sync/irq_spinlock.h"
#include "../../kernel/sync/lock_order.h"

using namespace YuanxiangOS::Sync;

// Compile-only probe. Never execute this object in a hosted process:
// irq_spinlock uses privileged interrupt-control instructions.
namespace {
AtomicU32 counter32;
AtomicU64 counter64;
SpinLock lock;
}

extern "C" uint64_t smp_atomic_probe(uint32_t value, uint64_t wide) {
    counter32.store_release(value);
    counter64.store_release(wide);
    uint32_t expected32 = counter32.load_acquire();
    uint64_t expected64 = counter64.load_acquire();
    counter32.compare_exchange_acq_rel(expected32, value + 1);
    counter64.compare_exchange_acq_rel(expected64, wide + 1);
    counter32.fetch_or_acq_rel(value);
    counter64.fetch_and_acq_rel(wide);
    return counter32.fetch_add_relaxed(1) + counter64.exchange_acq_rel(wide);
}

extern "C" uint64_t smp_spinlock_probe() {
    SpinGuard guard(lock);
    return counter64.fetch_add_relaxed(1);
}

extern "C" uint64_t smp_irq_spinlock_probe() {
    IrqSpinGuard guard(lock);
    return counter64.fetch_add_relaxed(1);
}

extern "C" bool smp_lock_order_probe(LockOrderTracker& tracker, const void* identity) {
    if (!tracker.record_acquire(LockRank::AddressSpace, identity)) return false;
    return tracker.record_release(identity);
}

#include "../../kernel/platform/cpu_local_access64.h"

extern "C" YuanxiangOS::Platform::CpuLocal::Context* smp_cpu_local_probe(
    YuanxiangOS::Platform::CpuLocal::Storage& storage) {
    return YuanxiangOS::Platform::CpuLocal::current(storage);
}

#include "../../kernel/memory/address_space_activity.h"

extern "C" bool smp_address_space_probe(
    YuanxiangOS::Memory::Smp::AddressSpaceActivity& activity,
    YuanxiangOS::Memory::Smp::AddressSpaceActivity::Invalidation& request) {
    return activity.begin_invalidation(request);
}

#include "../../kernel/platform/smp_work_gate.h"

extern "C" bool smp_work_gate_probe(YuanxiangOS::Platform::SmpFixture::WorkGate& gate,
                                    uint32_t id) {
    if (!gate.permitted(id)) return false;
    return gate.complete(id);
}

#include "../../kernel/platform/runtime_ipi_mailbox.h"

extern "C" bool smp_ipi_publish_probe(YuanxiangOS::Platform::RuntimeIpi::Mailbox& mailbox, uint64_t& generation) {
    return mailbox.publish(YuanxiangOS::Platform::RuntimeIpi::ProbeVector, 0, 0, generation);
}

extern "C" bool smp_ipi_receive_probe(YuanxiangOS::Platform::RuntimeIpi::Mailbox& mailbox) {
    YuanxiangOS::Platform::RuntimeIpi::Request request{};
    if (!mailbox.receive(YuanxiangOS::Platform::RuntimeIpi::ProbeVector, request)) return false;
    return mailbox.acknowledge(request.vector, request.generation);
}

#include "../../kernel/memory/tlb_leaf_transition.h"

extern "C" bool smp_replace_leaf_probe(uint64_t* entry, uint64_t expected,
                                       uintptr_t old_frame, uintptr_t new_frame) {
    return YuanxiangOS::Memory::Smp::replace_leaf(entry, expected, old_frame, new_frame);
}

#include "../../kernel/process/smp_scheduler.h"

extern "C" bool smp_scheduler_probe(YuanxiangOS::Process::Smp::Scheduler& scheduler) {
    using namespace YuanxiangOS::Process::Smp;
    TaskHandle task{};
    DispatchTicket run{};
    WaitTicket wait{};
    TaskSnapshot snapshot{};
    return scheduler.initialize(3) &&
           scheduler.create(0, 3, task) &&
           scheduler.migrate(task, 1) &&
           scheduler.claim(1, run) &&
           scheduler.begin_stop(run, StopAction::Blocked) &&
           scheduler.complete_stop(run, wait) &&
           scheduler.wake(wait, 0) &&
           scheduler.inspect(task, snapshot) &&
           scheduler.terminate(task) &&
           scheduler.retire(task);
}
