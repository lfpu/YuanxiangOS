#ifndef YUANXIANGOS_PROCESS_SMP_PROCESS_LIFETIME_H
#define YUANXIANGOS_PROCESS_SMP_PROCESS_LIFETIME_H

#include "smp_scheduler.h"

namespace YuanxiangOS::Process::Smp {

// Separate lifetime metadata from the process payload. The metadata must
// never be cleared by process-slot initialization or resource reclamation.
// A lease grants exclusive payload access, not permission to schedule or
// administer the process. Callers must independently establish authority.
// Kernel callers must exclude local IRQ reentry for all lock acquisitions.
class ProcessLifetime {
public:
    enum class Phase : uint8_t { Empty, Constructing, Live, Retiring, Quarantined };
    enum class Access : uint8_t { None, Management, Execution, Reclamation };
    struct Identity {
        uint64_t generation=0;
    };
    struct Lease {
        Identity identity{};
        uint64_t sequence=0;
        uint32_t cpu=NoCpu;
        Access access=Access::None;
    };
    struct Snapshot {
        Phase phase;
        Identity identity;
        Access access;
        uint32_t cpu;
    };

    bool reserve(uint32_t caller,Identity& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || phase_!=Phase::Empty || access_!=Access::None || generation_==UINT64_MAX) return false;
        ++generation_;
        phase_=Phase::Constructing;
        result={generation_};
        return true;
    }

    bool publish(uint32_t caller,Identity identity) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || !matches(identity) || phase_!=Phase::Constructing || access_!=Access::None) return false;
        phase_=Phase::Live;
        return true;
    }

    bool acquire_management(uint32_t caller,Identity identity,Lease& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || !matches(identity) || phase_!=Phase::Live) return false;
        return acquire(caller,Access::Management,result);
    }

    bool acquire_execution(uint32_t cpu,Identity identity,Lease& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (cpu>=CpuCapacity || !matches(identity) || phase_!=Phase::Live) return false;
        return acquire(cpu,Access::Execution,result);
    }

    bool validate(uint32_t cpu,const Lease& lease) noexcept {
        Sync::SpinGuard guard(lock_);
        return owns(cpu,lease);
    }

    // The owner must finish all payload access before releasing its lease.
    bool release(uint32_t cpu,const Lease& lease) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!owns(cpu,lease) || access_==Access::Reclamation) return false;
        clear_owner();
        return true;
    }

    // The caller must separately prove terminal scheduler state or an
    // unpublished construction failure. This class does not prove hardware
    // departure, TLB completion or resource reclamation.
    bool begin_reclaim(uint32_t caller,Identity identity,bool safe,Lease& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || !safe || !matches(identity) ||
            (phase_!=Phase::Live && phase_!=Phase::Constructing) || access_!=Access::None) return false;
        if (!acquire(caller,Access::Reclamation,result)) return false;
        phase_=Phase::Retiring;
        return true;
    }

    // An unsuccessful or uncertain cleanup permanently quarantines this
    // generation. Neither a later successful observation nor a stale lease
    // may silently return it to the free pool.
    bool finish_reclaim(uint32_t caller,const Lease& lease,bool confirmed) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || phase_!=Phase::Retiring || access_!=Access::Reclamation || !owns(caller,lease)) return false;
        phase_=confirmed ? Phase::Empty : Phase::Quarantined;
        clear_owner();
        return true;
    }

    Snapshot snapshot() noexcept {
        Sync::SpinGuard guard(lock_);
        return {phase_,{generation_},access_,cpu_};
    }

private:
    bool matches(Identity identity) const noexcept {
        return identity.generation && identity.generation==generation_;
    }
    bool acquire(uint32_t cpu,Access mode,Lease& result) noexcept {
        if (access_!=Access::None || sequence_==UINT64_MAX) return false;
        ++sequence_;
        access_=mode;
        cpu_=cpu;
        result={{generation_},sequence_,cpu,mode};
        return true;
    }
    bool owns(uint32_t cpu,const Lease& lease) const noexcept {
        return access_!=Access::None && matches(lease.identity) &&
            lease.sequence && sequence_==lease.sequence && cpu_==cpu &&
            lease.cpu==cpu && lease.access==access_;
    }
    void clear_owner() noexcept {
        access_=Access::None;
        cpu_=NoCpu;
    }
    Sync::SpinLock lock_;
    Phase phase_=Phase::Empty;
    Access access_=Access::None;
    uint32_t cpu_=NoCpu;
    uint64_t generation_=0;
    uint64_t sequence_=0;
};

}
#endif
