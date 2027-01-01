#include "../../kernel/runtime/idle_one_shot_policy.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Runtime;

int main() {
    IdleOneShotInputs input{};
    input.plan.complete=true;
    input.plan.delay_ns=9000000ULL;
    assert(idle_one_shot_delay(input)==0);
    input.authorized=true;
    input.calibrated=true;
    input.pit_owned=true;
    input.reference_valid=true;
    assert(idle_one_shot_delay(input)==9000000ULL);
    input.calibrated=false;
    assert(idle_one_shot_delay(input)==0);
    input.calibrated=true;
    input.pit_owned=false;
    assert(idle_one_shot_delay(input)==0);
    input.pit_owned=true;
    input.reference_valid=false;
    assert(idle_one_shot_delay(input)==0);
    input.reference_valid=true;
    input.plan.complete=false;
    assert(idle_one_shot_delay(input)==0);
    input.plan.complete=true;
    input.plan.missing_sources=1;
    assert(idle_one_shot_delay(input)==0);
    input.plan.missing_sources=0;
    std::puts("[PASS] Explicit authority and independent periodic reference required");

    input.plan.delay_ns=0;
    input.plan.immediate=true;
    assert(idle_one_shot_delay(input)==0);
    input.plan.immediate=false;
    input.plan.delay_ns=999999;
    assert(idle_one_shot_delay(input)==0);
    input.plan.delay_ns=1000000;
    assert(idle_one_shot_delay(input)==1000000);
    input.plan.delay_ns=9999999;
    assert(idle_one_shot_delay(input)==9999999);
    input.plan.delay_ns=10000000;
    assert(idle_one_shot_delay(input)==0);
    input.plan.delay_ns=UINT64_MAX;
    assert(idle_one_shot_delay(input)==0);
    std::puts("[PASS] Bounded short deadlines and conservative periodic fallback");

    assert(classify_idle_wake(10,11,true)==IdleWakeResult::Delivered);
    assert(classify_idle_wake(10,10,true)==IdleWakeResult::Interrupted);
    assert(classify_idle_wake(10,12,true)==IdleWakeResult::Invalid);
    assert(classify_idle_wake(10,9,true)==IdleWakeResult::Invalid);
    assert(classify_idle_wake(10,11,false)==IdleWakeResult::Invalid);
    assert(classify_idle_wake(UINT64_MAX-1,UINT64_MAX,true)==IdleWakeResult::Delivered);
    std::puts("[PASS] Delivery attribution, early interruption and invalid lifecycle rejection");
    std::puts("[PASS] Idle one-shot policy acceptance 3/3");
}
