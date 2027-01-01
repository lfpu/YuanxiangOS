#include "../../kernel/runtime/wake_deadline.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Runtime;
using W=WakeDeadline;

int main() {
    W unknown;
    auto p=unknown.plan();
    assert(!p.complete && !p.immediate && p.delay_ns==W::PeriodicNs);
    assert(p.missing_sources==W::AllSources);
    assert(p.limiting_sources==W::AllSources);
    assert(!unknown.constrain(WakeSource::Count,0));
    assert(unknown.constrain(WakeSource::Storage,1000));
    p=unknown.plan();
    assert(!p.complete && p.delay_ns==1000);
    std::puts("[PASS] Unknown services retain conservative periodic bounds");

    W complete;
    for (uint32_t i=0;i<W::SourceCount;++i)
        assert(complete.no_deadline(static_cast<WakeSource>(i)));
    assert(complete.plan().complete && complete.plan().delay_ns==UINT64_MAX);
    assert(complete.constrain(WakeSource::Network,20000000));
    assert(complete.constrain(WakeSource::Storage,5000000));
    assert(complete.constrain(WakeSource::Serial,5000000));
    assert(complete.constrain(WakeSource::Storage,9000000));
    assert(complete.no_deadline(WakeSource::Serial));
    p=complete.plan();
    assert(p.complete && p.delay_ns==5000000);
    assert(p.limiting_sources==((1u<<static_cast<uint32_t>(WakeSource::Storage)) |
                               (1u<<static_cast<uint32_t>(WakeSource::Serial))));
    assert(complete.constrain(WakeSource::ProcessWait,0));
    assert(complete.plan().immediate && complete.plan().delay_ns==0);
    std::puts("[PASS] Minimum deadline, shared limit and non-relaxing updates");

    assert(W::tick_deadline(0)==0 && W::tick_deadline(1)==0);
    assert(W::tick_deadline(2)==W::PeriodicNs);
    assert(W::tick_deadline(0x7fffffffu)==uint64_t(0x7ffffffeu)*W::PeriodicNs);
    assert(W::remaining(100,120,50)==30);
    assert(W::remaining(100,150,50)==0);
    assert(W::remaining(100,151,50)==0);
    assert(W::remaining(100,99,50)==0);
    assert(W::remaining(100,UINT64_MAX,50)==0);
    std::puts("[PASS] Conservative tick phase, elapsed deadlines and invalid clocks");
    std::puts("[PASS] Wake deadline acceptance 3/3");
}
