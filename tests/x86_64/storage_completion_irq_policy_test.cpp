#include "../../kernel/storage/completion_irq_policy.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Storage::CompletionIrq;

int main() {
    Hint hint;
    assert(!hint.notify());
    assert(!hint.arm(0));
    assert(hint.arm(1));
    assert(!hint.arm(2));
    assert(!hint.pending(1));
    assert(hint.notify());
    assert(hint.pending(1));
    assert(!hint.pending(2));
    assert(!hint.notify());
    assert(!hint.retire(2));
    assert(hint.pending(1));
    assert(hint.retire(1));
    assert(!hint.notify());
    assert(hint.arm(2));
    assert(!hint.pending(1) && !hint.pending(2));
    assert(hint.notify());
    assert(hint.pending(2));
    assert(hint.retire(2));
    std::puts("[PASS] Bounded IRQ hint and request generation lifecycle");

    assert(hint.arm(3));
    hint.quarantine();
    assert(hint.active() && hint.fault());
    assert(!hint.pending(3) && !hint.notify());
    assert(hint.retire(3));
    assert(!hint.arm(4));
    assert(!release_allowed(false,false));
    assert(!release_allowed(true,false));
    assert(!release_allowed(false,true));
    assert(release_allowed(true,true));
    std::puts("[PASS] Quarantine and independent teardown confirmation");

    assert(wake_delay(false,false,false,true,0,0)==UINT64_MAX);
    assert(wake_delay(true,false,false,true,0,0)==10000000ULL);
    assert(wake_delay(true,true,false,true,0,0)==0);
    assert(wake_delay(true,false,true,true,0,0)==0);
    assert(wake_delay(true,false,false,false,0,0)==0);
    assert(wake_delay(true,false,false,true,995,0)==4000000ULL);
    assert(wake_delay(true,false,false,true,999,0)==0);
    assert(wake_delay(true,false,false,true,1000,0)==0);
    assert(wake_delay(true,false,false,true,0,39999999u)==0);
    assert(wake_delay(true,false,false,true,UINT32_MAX,UINT32_MAX)==0);
    std::puts("[PASS] Missing IRQ retains bounded polling and timeout fallback");
    std::puts("[PASS] Storage completion IRQ policy acceptance 3/3");
    return 0;
}
