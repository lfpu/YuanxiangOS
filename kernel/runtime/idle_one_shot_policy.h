#ifndef YUANXIANGOS_RUNTIME_IDLE_ONE_SHOT_POLICY_H
#define YUANXIANGOS_RUNTIME_IDLE_ONE_SHOT_POLICY_H

#include <stdint.h>
#include "wake_deadline.h"

namespace YuanxiangOS::Runtime {

struct IdleOneShotInputs {
    bool authorized=false;
    bool calibrated=false;
    bool pit_owned=false;
    bool reference_valid=false;
    WakeDeadline::Plan plan{};
};

// This experimental path supplements, never replaces, periodic PIT wakeups.
// A zero conservative deadline is not proof of runnable work and must not
// cause an unbounded busy loop. Very short requests retain periodic fallback.
constexpr uint64_t idle_one_shot_delay(const IdleOneShotInputs& input) noexcept {
    constexpr uint64_t MinimumDelayNs=1000000ULL;
    if (!input.authorized || !input.calibrated || !input.pit_owned ||
        !input.reference_valid || !input.plan.complete || input.plan.immediate ||
        input.plan.missing_sources || input.plan.delay_ns<MinimumDelayNs ||
        input.plan.delay_ns>=WakeDeadline::PeriodicNs) return 0;
    return input.plan.delay_ns;
}

enum class IdleWakeResult : uint8_t { Delivered, Interrupted, Invalid };

constexpr IdleWakeResult classify_idle_wake(uint64_t before,uint64_t after,
                                            bool stopped) noexcept {
    if (!stopped || after<before || after-before>1) return IdleWakeResult::Invalid;
    return after==before ? IdleWakeResult::Interrupted : IdleWakeResult::Delivered;
}

}
#endif
