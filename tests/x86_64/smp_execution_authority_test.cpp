#include "../../kernel/process/smp_execution_authority.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <thread>

using namespace YuanxiangOS::Process::Smp;
using A=ExecutionAuthority;

static void lifecycle() {
    A a;
    A::Lease bsp,ap,previous;
    A::Snapshot s;
    assert(!a.claim(0,bsp));
    assert(!a.initialize(0));
    assert(!a.initialize(A::ValidMask+1));
    assert(a.initialize(7));
    assert(!a.initialize(7));
    assert(a.management_allowed(0));
    assert(!a.management_allowed(1));
    assert(!a.claim(1,ap));
    assert(!a.grant(1,2,2));
    assert(!a.grant(0,2,0));
    assert(!a.grant(0,8,8));
    assert(!a.grant(0,1,1));
    assert(a.grant(0,6,6));
    assert(!a.grant(0,2,2));
    assert(a.claim(0,bsp));
    assert(a.claim(1,ap));
    previous=ap;
    assert(!a.claim(1,ap));
    assert(!a.depart(0,ap));
    assert(!a.begin_revoke(1,2));
    assert(!a.begin_revoke(0,1));
    assert(a.begin_revoke(0,2));
    assert(!a.finish_revoke(0,2,2));
    assert(a.depart(1,ap));
    assert(!a.depart(1,ap));
    assert(!a.claim(1,ap));
    assert(!a.finish_revoke(0,2,0));
    assert(a.finish_revoke(0,2,2));
    assert(!a.claim(1,ap));
    assert(a.grant(0,2,2));
    assert(a.claim(1,ap));
    assert(ap.generation>previous.generation);
    assert(!a.depart(1,previous));
    assert(a.depart(1,ap));
    assert(a.depart(0,bsp));
    assert(a.snapshot(s));
    assert(s.prepared==7 && s.authorized==7 && !s.active && !s.draining && !s.uncertain);
    std::puts("[PASS] Separate management and execution authority; generation-bound leases and two-phase revocation");
}

static void uncertainty() {
    A a;
    A::Lease lease;
    A::Snapshot s;
    assert(a.initialize(3));
    assert(a.grant(0,2,2));
    assert(a.claim(1,lease));
    assert(a.mark_uncertain(0,2));
    assert(!a.finish_revoke(0,2,2));
    assert(a.depart(1,lease));
    assert(!a.finish_revoke(0,2,2));
    assert(!a.claim(1,lease));
    assert(!a.grant(0,2,2));
    assert(a.snapshot(s));
    assert(s.authorized==3 && s.draining==2 && s.uncertain==2 && !s.active);
    std::puts("[PASS] Uncertain CPU retains authorization metadata and rejects reuse even after late departure");
}

static void concurrent() {
    A a;
    assert(a.initialize(A::ValidMask));
    assert(a.grant(0,A::ValidMask&~1u,A::ValidMask));
    std::atomic<unsigned> arrived{0};
    std::thread workers[CpuCapacity];
    for (uint32_t cpu=0;cpu<CpuCapacity;++cpu) {
        workers[cpu]=std::thread([&,cpu] {
            ++arrived;
            while (arrived.load()!=CpuCapacity) std::this_thread::yield();
            A::Lease last;
            for (unsigned n=0;n<10000;++n) {
                A::Lease now;
                assert(a.claim(cpu,now));
                assert(now.generation==last.generation+1);
                assert(!a.depart(cpu,last));
                assert(!a.claim(cpu,last));
                assert(a.depart(cpu,now));
                last=now;
            }
        });
    }
    for (auto& worker:workers) worker.join();
    A::Snapshot s;
    assert(a.snapshot(s) && !s.active);
    assert(a.begin_revoke(0,A::ValidMask&~1u));
    assert(a.finish_revoke(0,A::ValidMask&~1u,A::ValidMask));
    assert(a.snapshot(s) && s.authorized==1 && !s.draining);
    std::puts("[PASS] Eight concurrent CPU owners, 80000 generation-bound execution lifetimes");
}

static void staged_preparation() {
    A a;
    A::Lease lease,old;
    A::Snapshot s;
    assert(a.initialize(1));
    assert(!a.register_prepared(1,2));
    assert(!a.register_prepared(0,0));
    assert(!a.register_prepared(0,1));
    assert(!a.register_prepared(0,0x80000000u));
    assert(!a.grant(0,2,2));
    assert(a.claim(0,lease));
    assert(!a.register_prepared(0,2));
    assert(a.depart(0,lease));
    assert(a.register_prepared(0,6));
    assert(!a.register_prepared(0,6));
    assert(a.snapshot(s) && s.prepared==7 && s.authorized==1);
    assert(!a.claim(1,lease));
    assert(!a.grant(0,6,2));
    assert(a.grant(0,6,6));
    assert(a.claim(1,lease));
    old=lease;
    assert(a.validate(1,lease));
    assert(!a.validate(2,lease));
    assert(!a.management_allowed(1));
    assert(a.begin_revoke(0,6));
    assert(a.validate(1,lease));
    assert(!a.claim(2,old));
    assert(!a.finish_revoke(0,6,6));
    assert(a.depart(1,lease));
    assert(!a.validate(1,lease));
    assert(a.finish_revoke(0,6,6));
    assert(!a.claim(1,lease));
    assert(a.grant(0,6,6));
    assert(a.claim(1,lease));
    assert(!a.validate(1,old));
    assert(a.validate(1,lease));
    assert(a.depart(1,lease));
    assert(a.begin_revoke(0,6));
    assert(a.finish_revoke(0,6,6));
    assert(a.snapshot(s) && s.authorized==1 && !s.active && !s.draining);
    std::puts("[PASS] Staged CPU preparation, explicit grant and live lease validation");
}

int main() {
    staged_preparation();
    lifecycle();
    uncertainty();
    concurrent();
    std::puts("[PASS] SMP execution authority acceptance 4/4");
}
