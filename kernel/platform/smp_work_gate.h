#ifndef YUANXIANGOS_PLATFORM_SMP_WORK_GATE_H
#define YUANXIANGOS_PLATFORM_SMP_WORK_GATE_H

#include <stdint.h>
#include "cpu_runtime_table.h"
#include "../sync/atomic.h"

namespace YuanxiangOS::Platform::SmpFixture {

constexpr uint32_t WorkerMask = (1u << CpuRuntime::MaxRuntimeCpus) - 1u;

enum class WorkState : uint32_t {
    Uninitialized = 0,
    Waiting = 1,
    Running = 2,
    Completed = 3,
    Aborted = 4
};

// One-shot work gate. Storage must survive until the end of this boot.
// The controller initializes before publication, never resets the gate,
// and only starts work after all selected CPUs have independently arrived.
class WorkGate {
public:
    constexpr WorkGate() noexcept = default;
    WorkGate(const WorkGate&) = delete;
    WorkGate& operator=(const WorkGate&) = delete;
    WorkGate(WorkGate&&) = delete;
    WorkGate& operator=(WorkGate&&) = delete;

    bool initialize(uint32_t targets) noexcept {
        if (state() != WorkState::Uninitialized || !targets ||
            (targets & ~WorkerMask) || !(targets & 1u)) return false;
        targets_ = targets;
        state_.store_release(static_cast<uint32_t>(WorkState::Waiting));
        return true;
    }
    WorkState state() const noexcept {
        return static_cast<WorkState>(state_.load_acquire());
    }
    uint32_t targets() const noexcept {
        if (state() == WorkState::Uninitialized) return 0;
        return targets_;
    }
    uint32_t arrived() const noexcept { return arrived_.load_acquire(); }
    uint32_t completed() const noexcept { return completed_.load_acquire(); }
    uint32_t failed() const noexcept { return failed_.load_acquire(); }

    bool arrive(uint32_t id) noexcept {
        if (state() != WorkState::Waiting || !selected(id)) return false;
        const uint32_t bit = 1u << id;
        return !(arrived_.fetch_or_acq_rel(bit) & bit);
    }

    // BSP only. All participants must have arrived before work is released.
    bool start() noexcept {
        if (state() != WorkState::Waiting || arrived() != targets_ || failed()) return false;
        uint32_t expected = static_cast<uint32_t>(WorkState::Waiting);
        return state_.compare_exchange_acq_rel(expected, static_cast<uint32_t>(WorkState::Running));
    }

    bool permitted(uint32_t id) const noexcept {
        if (state() != WorkState::Running || !selected(id)) return false;
        const uint32_t bit = 1u << id;
        return (arrived() & bit) && !(completed() & bit) && !(failed() & bit);
    }

    // Workers publish all result fields before completion. The BSP reads
    // those fields only after acquiring the complete result bitmap.
    bool complete(uint32_t id) noexcept {
        if (!permitted(id)) return false;
        const uint32_t bit = 1u << id;
        return !(completed_.fetch_or_acq_rel(bit) & bit);
    }

    // Any selected worker may abort. No abort path resets shared storage.
    // An in-flight worker can still finish its current operation; the
    // controller must never treat Aborted as proof of quiescence.
    bool fail(uint32_t id) noexcept {
        const auto observed = state();
        if (observed != WorkState::Waiting && observed != WorkState::Running) return false;
        if (!selected(id)) return false;
        failed_.fetch_or_acq_rel(1u << id);
        abort();
        return true;
    }

    bool abort() noexcept {
        uint32_t observed = state_.load_acquire();
        for (;;) {
            if (observed != static_cast<uint32_t>(WorkState::Waiting) &&
                observed != static_cast<uint32_t>(WorkState::Running)) return false;
            if (state_.compare_exchange_acq_rel(observed, static_cast<uint32_t>(WorkState::Aborted)))
                return true;
        }
    }

    // BSP only. Completion requires every selected participant's result.
    bool finish() noexcept {
        if (state() != WorkState::Running || completed() != targets_ || failed()) return false;
        uint32_t expected = static_cast<uint32_t>(WorkState::Running);
        return state_.compare_exchange_acq_rel(expected, static_cast<uint32_t>(WorkState::Completed));
    }
private:
    bool selected(uint32_t id) const noexcept {
        return id < CpuRuntime::MaxRuntimeCpus && (targets_ & (1u << id));
    }
    uint32_t targets_ = 0;
    Sync::AtomicU32 state_{0};
    Sync::AtomicU32 arrived_{0};
    Sync::AtomicU32 completed_{0};
    Sync::AtomicU32 failed_{0};
};

}
#endif
