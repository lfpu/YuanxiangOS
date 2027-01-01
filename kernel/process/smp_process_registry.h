#ifndef YUANXIANGOS_PROCESS_SMP_PROCESS_REGISTRY_H
#define YUANXIANGOS_PROCESS_SMP_PROCESS_REGISTRY_H

#include "smp_process_lifetime.h"

namespace YuanxiangOS::Process::Smp {

// Permanent index metadata, independent of mutable process payloads.
// The registry never exposes a payload pointer. Successful lookup returns
// an index together with an already acquired generation-bound lease.
// Nested lock order: Scheduler -> Registry -> Lifetime.
class ProcessRegistry {
public:
    using Lifetime=ProcessLifetime;
    struct Reference {
        uint32_t index=TaskCapacity;
        uint32_t pid=0;
        TaskHandle task{};
        Lifetime::Lease lease{};
    };

    bool publish(uint32_t caller,uint32_t index,uint32_t pid,TaskHandle task,
                 Lifetime::Identity identity,Lifetime& lifetime) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || index>=TaskCapacity || !pid || !task.generation ||
            task.slot>=TaskCapacity || !identity.generation || entry(index).present) return false;
        for (const auto& item:entries_) {
            if (item.present && (item.pid==pid || same_task(item.task,task) ||
                item.lifetime==&lifetime)) return false;
        }
        const auto state=lifetime.snapshot();
        if (state.phase!=Lifetime::Phase::Live || state.access!=Lifetime::Access::None ||
            state.identity.generation!=identity.generation) return false;
        entry(index)={true,pid,task,identity,&lifetime};
        return true;
    }

    bool contains_pid(uint32_t pid) noexcept {
        Sync::SpinGuard guard(lock_);
        for (const auto& item:entries_) if (item.present && item.pid==pid) return true;
        return false;
    }

    bool acquire_pid(uint32_t caller,uint32_t pid,Reference& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || !pid) return false;
        for (uint32_t index=0;index<TaskCapacity;++index) {
            auto& item=entry(index);
            if (!item.present || item.pid!=pid) continue;
            Lifetime::Lease lease{};
            if (!item.lifetime->acquire_management(caller,item.identity,lease)) return false;
            result={index,item.pid,item.task,lease};
            return true;
        }
        return false;
    }

    // Enumeration acquires ownership using permanent metadata only.
    // Never read a mutable payload to discover its current generation.
    bool acquire_index(uint32_t caller,uint32_t index,Reference& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || index>=TaskCapacity) return false;
        auto& item=entry(index);
        if (!item.present) return false;
        Lifetime::Lease lease{};
        if (!item.lifetime->acquire_management(caller,item.identity,lease)) return false;
        result={index,item.pid,item.task,lease};
        return true;
    }
    bool acquire_task(uint32_t cpu,TaskHandle task,Reference& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (cpu>=CpuCapacity || !task.generation) return false;
        for (uint32_t index=0;index<TaskCapacity;++index) {
            auto& item=entry(index);
            if (!item.present || !same_task(item.task,task)) continue;
            Lifetime::Lease lease{};
            if (!item.lifetime->acquire_execution(cpu,item.identity,lease)) return false;
            result={index,item.pid,item.task,lease};
            return true;
        }
        return false;
    }

    bool release(uint32_t cpu,const Reference& ref) noexcept {
        Sync::SpinGuard guard(lock_);
        if (ref.index>=TaskCapacity) return false;
        auto& item=entry(ref.index);
        return matches(item,ref) && item.lifetime->release(cpu,ref.lease);
    }

    // The caller supplies independent terminal scheduler and hardware
    // departure evidence. Remove visibility only after acquiring exclusive
    // reclamation ownership; failed attempts leave the index unchanged.
    bool withdraw(uint32_t caller,uint32_t index,Lifetime::Identity identity,
                  bool safe,Lifetime::Lease& lease) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || index>=TaskCapacity || !safe) return false;
        auto& item=entry(index);
        if (!item.present || item.identity.generation!=identity.generation ||
            !item.lifetime->begin_reclaim(caller,identity,safe,lease)) return false;
        item={};
        return true;
    }

    uint32_t count() noexcept {
        Sync::SpinGuard guard(lock_);
        uint32_t total=0;
        for (const auto& item:entries_) if (item.present) ++total;
        return total;
    }

private:
    struct Entry {
        bool present=false;
        uint32_t pid=0;
        TaskHandle task{};
        Lifetime::Identity identity{};
        Lifetime* lifetime=nullptr;
    };
    Entry& entry(uint32_t index) noexcept { return *(entries_+index); }
    static bool matches(const Entry& item,const Reference& ref) noexcept {
        return item.present && item.pid==ref.pid && same_task(item.task,ref.task) &&
            item.identity.generation==ref.lease.identity.generation;
    }
    Sync::SpinLock lock_;
    Entry entries_[TaskCapacity]{};
};

}
#endif
