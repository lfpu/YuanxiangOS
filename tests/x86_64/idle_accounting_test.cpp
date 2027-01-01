#include "../../kernel/runtime/idle_accounting.h"
#include <cassert>
#include <cstdio>

using YuanxiangOS::Runtime::IdleAccounting;

int main() {
    IdleAccounting idle;
    idle.reset(100);
    assert(idle.enter(120));
    assert(idle.snapshot(125).active);
    assert(idle.leave(150));
    idle.defer();
    assert(idle.enter(170));
    assert(idle.leave(220));
    const auto normal=idle.snapshot(250);
    assert(normal.entries==2 && normal.returns==2);
    assert(normal.elapsed_ns==150 && normal.idle_ns==80);
    assert(normal.maximum_idle_ns==50 && normal.deferred_entries==1);
    assert(!normal.active && !normal.invalid_samples);
    std::puts("[PASS] Idle accounting and active interval exclusion");

    assert(!idle.leave(251));
    assert(!idle.enter(219));
    assert(idle.enter(260));
    assert(!idle.enter(261));
    assert(!idle.leave(259));
    assert(!idle.enter(UINT64_MAX));
    const auto faults=idle.snapshot(270);
    assert(faults.invalid_samples==5 && !faults.active);
    assert(faults.entries==3 && faults.returns==3 && faults.idle_ns==80);
    std::puts("[PASS] Regression, invalid state and invalid timestamp rejection");

    idle.reset(0);
    assert(idle.enter(0));
    assert(idle.leave(UINT64_MAX-2));
    assert(idle.enter(UINT64_MAX-2));
    assert(idle.leave(UINT64_MAX-1));
    const auto large=idle.snapshot(UINT64_MAX-1);
    assert(large.idle_ns==UINT64_MAX-1);
    assert(large.elapsed_ns==large.idle_ns);
    assert(large.maximum_idle_ns==UINT64_MAX-2);
    idle.reset(100);
    assert(idle.enter(100) && idle.leave(100));
    assert(idle.snapshot(100).idle_ns==0);
    std::puts("[PASS] Wide counters, reset and zero-duration samples");
    std::puts("[PASS] Idle accounting acceptance 3/3");
}
