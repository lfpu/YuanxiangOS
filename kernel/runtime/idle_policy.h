#ifndef YUANXIANGOS_RUNTIME_IDLE_POLICY_H
#define YUANXIANGOS_RUNTIME_IDLE_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Runtime {

// This initial policy never stretches or disables the periodic clock.
// A changed tick means that previously polled work may require service.
struct IdleInputs {
    bool interrupts_enabled=false;
    bool periodic_clock_ready=false;
    bool wake_snapshot_valid=false;
    bool immediate_work=false;
    uint64_t observed_tick=0;
    uint64_t current_tick=0;
};

enum class IdleDecision : uint8_t {
    HaltPeriodic,
    RetryRuntime,
    UnsafeInterruptState,
    ClockUnavailable
};

constexpr IdleDecision decide_idle(const IdleInputs& input) noexcept {
    if (!input.interrupts_enabled) return IdleDecision::UnsafeInterruptState;
    if (!input.periodic_clock_ready) return IdleDecision::ClockUnavailable;
    if (!input.wake_snapshot_valid || input.immediate_work ||
        input.observed_tick!=input.current_tick) return IdleDecision::RetryRuntime;
    return IdleDecision::HaltPeriodic;
}

}
#endif
