#include "../../kernel/runtime/idle_policy.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Runtime;

int main() {
    IdleInputs input{true,true,true,false,100,100};
    assert(decide_idle(input)==IdleDecision::HaltPeriodic);
    input.immediate_work=true;
    assert(decide_idle(input)==IdleDecision::RetryRuntime);
    input.immediate_work=false;
    input.current_tick=101;
    assert(decide_idle(input)==IdleDecision::RetryRuntime);
    input.current_tick=100;
    input.wake_snapshot_valid=false;
    assert(decide_idle(input)==IdleDecision::RetryRuntime);
    std::puts("[PASS] Pending work, stale tick and invalid snapshot reject idle entry");

    input.wake_snapshot_valid=true;
    input.interrupts_enabled=false;
    assert(decide_idle(input)==IdleDecision::UnsafeInterruptState);
    input.interrupts_enabled=true;
    input.periodic_clock_ready=false;
    assert(decide_idle(input)==IdleDecision::ClockUnavailable);
    input.periodic_clock_ready=true;
    assert(decide_idle(input)==IdleDecision::HaltPeriodic);
    std::puts("[PASS] Interrupt state and periodic clock prerequisites");

    input.observed_tick=UINT64_MAX;
    input.current_tick=0;
    assert(decide_idle(input)==IdleDecision::RetryRuntime);
    input.observed_tick=0;
    assert(decide_idle(input)==IdleDecision::HaltPeriodic);
    std::puts("[PASS] Tick wrap cannot authorize stale idle entry");
    std::puts("[PASS] Idle policy acceptance 3/3");
}
