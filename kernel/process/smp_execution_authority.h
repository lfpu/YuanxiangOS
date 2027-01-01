#ifndef YUANXIANGOS_PROCESS_SMP_EXECUTION_AUTHORITY_H
#define YUANXIANGOS_PROCESS_SMP_EXECUTION_AUTHORITY_H

#include "smp_scheduler.h"

namespace YuanxiangOS::Process::Smp {

// Execution authorization is independent of CPU discovery and management
// authority. All transitions are serialized; hardware proof remains the
// responsibility of the trusted caller. No wait or callback under lock.
class ExecutionAuthority {
public:
    struct Lease {
        uint32_t cpu=NoCpu;
        uint64_t generation=0;
    };
    struct Snapshot {
        uint32_t prepared;
        uint32_t authorized;
        uint32_t active;
        uint32_t draining;
        uint32_t uncertain;
    };
    static constexpr uint32_t ValidMask=(1u<<CpuCapacity)-1u;

    ExecutionAuthority() noexcept = default;
    ExecutionAuthority(const ExecutionAuthority&)=delete;
    ExecutionAuthority& operator=(const ExecutionAuthority&)=delete;

    bool initialize(uint32_t prepared) noexcept {
        Sync::SpinGuard guard(lock_);
        if (initialized_ || !(prepared&1u) || (prepared&~ValidMask)) return false;
        prepared_=prepared;
        authorized_=1u;
        initialized_=true;
        return true;
    }

    bool management_allowed(uint32_t cpu) noexcept {
        Sync::SpinGuard guard(lock_);
        return initialized_ && cpu==0;
    }

    // Register additional prepared CPU resources without granting execution.
    // Preparation alone is not hardware quiescence confirmation.
    bool register_prepared(uint32_t caller,uint32_t mask) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || caller!=0 || !mask || (mask&~ValidMask) ||
            (mask&prepared_) || active_ || draining_ || uncertain_) return false;
        prepared_|=mask;
        return true;
    }

    bool validate(uint32_t owner,const Lease& lease) noexcept {
        Sync::SpinGuard guard(lock_);
        return owns(owner,lease);
    }

    // BSP grants execution only after the platform has independently
    // established private resources and confirmed the AP is quiescent.
    bool grant(uint32_t caller,uint32_t mask,uint32_t confirmed) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || caller!=0 || !mask || (mask&1u) ||
            (mask&~prepared_) || (mask&~confirmed) ||
            (mask&(authorized_|active_|draining_|uncertain_))) return false;
        authorized_|=mask;
        return true;
    }

    bool claim(uint32_t cpu,Lease& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || cpu>=CpuCapacity) return false;
        const uint32_t bit=1u<<cpu;
        if (!(authorized_&bit) || ((active_|draining_|uncertain_)&bit) ||
            generations_[cpu]==UINT64_MAX) return false;
        ++generations_[cpu];
        active_|=bit;
        result={cpu,generations_[cpu]};
        return true;
    }

    // Only the owner can confirm departure after saving context, leaving
    // the task CR3 and stack, and restoring the CPU-local environment.
    bool depart(uint32_t owner,const Lease& lease) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!owns(owner,lease)) return false;
        active_&=~(1u<<owner);
        return true;
    }

    // Phase one of revocation blocks new claims without disturbing any
    // active execution. The BSP continues to own management authority.
    bool begin_revoke(uint32_t caller,uint32_t mask) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || caller!=0 || !mask || (mask&1u) ||
            (mask&~authorized_) || (mask&(draining_|uncertain_))) return false;
        draining_|=mask;
        return true;
    }

    // Phase two requires explicit quiescence confirmation, not merely an
    // empty run queue. Failed or uncertain CPUs must retain their resources.
    bool finish_revoke(uint32_t caller,uint32_t mask,uint32_t confirmed) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || caller!=0 || !mask || (mask&~draining_) ||
            (mask&~confirmed) || (mask&(active_|uncertain_))) return false;
        authorized_&=~mask;
        draining_&=~mask;
        return true;
    }

    bool mark_uncertain(uint32_t caller,uint32_t mask) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || caller!=0 || !mask || (mask&1u) ||
            (mask&~authorized_)) return false;
        uncertain_|=mask;
        draining_|=mask;
        return true;
    }

    bool snapshot(Snapshot& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_) return false;
        result={prepared_,authorized_,active_,draining_,uncertain_};
        return true;
    }

private:
    bool owns(uint32_t owner,const Lease& lease) const noexcept {
        return initialized_ && owner<CpuCapacity && owner==lease.cpu &&
               lease.generation && generations_[owner]==lease.generation &&
               (active_&(1u<<owner));
    }
    Sync::SpinLock lock_;
    uint64_t generations_[CpuCapacity]{};
    uint32_t prepared_=0;
    uint32_t authorized_=0;
    uint32_t active_=0;
    uint32_t draining_=0;
    uint32_t uncertain_=0;
    bool initialized_=false;
};

}
#endif
