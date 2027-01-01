#include "../../kernel/process/smp_process_lifetime.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <thread>

using namespace YuanxiangOS::Process::Smp;
using L=ProcessLifetime;

static void lifecycle() {
    L life;
    L::Identity identity{},next{};
    L::Lease execution{},management{},retirement{},stale{};
    assert(!life.reserve(1,identity));
    assert(life.reserve(0,identity));
    assert(!life.reserve(0,next));
    assert(!life.acquire_execution(0,identity,execution));
    assert(!life.acquire_management(0,identity,management));
    assert(!life.publish(1,identity));
    assert(life.publish(0,identity));
    assert(!life.publish(0,identity));
    assert(!life.acquire_management(1,identity,management));
    assert(!life.acquire_execution(CpuCapacity,identity,execution));
    assert(life.acquire_execution(1,identity,execution));
    stale=execution;
    assert(life.validate(1,execution));
    assert(!life.validate(0,execution));
    assert(!life.acquire_management(0,identity,management));
    assert(!life.begin_reclaim(0,identity,true,retirement));
    assert(!life.release(0,execution));
    assert(life.release(1,execution));
    assert(!life.release(1,stale));
    assert(life.acquire_management(0,identity,management));
    assert(!life.acquire_execution(1,identity,execution));
    assert(!life.begin_reclaim(0,identity,true,retirement));
    assert(life.release(0,management));
    assert(!life.begin_reclaim(0,identity,false,retirement));
    assert(life.begin_reclaim(0,identity,true,retirement));
    assert(!life.acquire_execution(1,identity,execution));
    assert(!life.release(0,retirement));
    assert(!life.finish_reclaim(0,stale,true));
    assert(life.finish_reclaim(0,retirement,true));
    assert(life.reserve(0,next));
    assert(next.generation>identity.generation);
    assert(!life.publish(0,identity));
    assert(life.publish(0,next));
    assert(!life.acquire_execution(1,identity,execution));
    assert(life.acquire_execution(1,next,execution));
    assert(!life.release(1,stale));
    assert(life.release(1,execution));
    std::puts("[PASS] Generation-bound payload ownership and exclusive retirement");
}

static void failed_cleanup() {
    L life;
    L::Identity id{},next{};
    L::Lease lease{};
    assert(life.reserve(0,id));
    assert(life.begin_reclaim(0,id,true,lease));
    assert(life.finish_reclaim(0,lease,false));
    assert(life.snapshot().phase==L::Phase::Quarantined);
    assert(!life.reserve(0,next));
    assert(!life.publish(0,id));
    assert(!life.begin_reclaim(0,id,true,lease));
    assert(!life.finish_reclaim(0,lease,true));
    assert(!life.acquire_management(0,id,lease));
    std::puts("[PASS] Failed construction cleanup retains quarantined generation");
}

struct Worker {
    L* life;
    L::Identity identity;
    uint32_t cpu;
    std::atomic<unsigned>* occupants;
    uint64_t* payload;
    void operator()() const {
        for (unsigned n=0;n<10000;++n) {
            L::Lease lease{};
            while (!life->acquire_execution(cpu,identity,lease)) std::this_thread::yield();
            assert(occupants->fetch_add(1)==0);
            ++*payload;
            assert(occupants->fetch_sub(1)==1);
            assert(life->release(cpu,lease));
        }
    }
};

static void concurrent() {
    L life;
    L::Identity identity{};
    assert(life.reserve(0,identity));
    assert(life.publish(0,identity));
    std::atomic<unsigned> occupants{0};
    uint64_t payload=0;
    std::thread workers[CpuCapacity];
    for (uint32_t cpu=0;cpu<CpuCapacity;++cpu) workers[cpu]=std::thread(Worker{&life,identity,cpu,&occupants,&payload});
    for (auto& worker:workers) worker.join();
    assert(payload==uint64_t(CpuCapacity)*10000 && !occupants.load());
    L::Lease retirement{};
    assert(life.begin_reclaim(0,identity,true,retirement));
    assert(life.finish_reclaim(0,retirement,true));
    std::puts("[PASS] Eight workers, 80000 exclusive payload accesses");
}

struct JointClaim {
    L& life;
    L::Identity identity;
    L::Lease& lease;
    TaskHandle expected;
    uint32_t cpu;
    bool operator()(TaskHandle task) const noexcept {
        return same_task(task,expected) && life.acquire_execution(cpu,identity,lease);
    }
};

struct JointStop {
    L& life;
    L::Lease& lease;
    uint32_t cpu;
    void operator()(const WaitTicket&) const noexcept {
        assert(life.release(cpu,lease));
    }
};

static void joint_scheduler_ownership() {
    Scheduler scheduler;
    L life;
    L::Identity identity{};
    L::Lease management{},execution{},retirement{};
    TaskHandle task{};
    DispatchTicket run{};
    TaskSnapshot snapshot{};
    WaitTicket wait{};
    assert(scheduler.initialize(3));
    assert(life.reserve(0,identity));
    assert(life.publish(0,identity));
    assert(scheduler.create(0,3,task));
    assert(life.acquire_management(0,identity,management));
    // Management contention must not remove the task, advance its dispatch
    // generation or publish a partially acquired execution owner.
    assert(!scheduler.claim_if(0,run,JointClaim{life,identity,execution,task,0}));
    assert(!run.generation && !execution.sequence);
    assert(scheduler.queued(0)==1);
    assert(scheduler.inspect(task,snapshot));
    assert(snapshot.state==TaskState::Ready && !snapshot.dispatch_generation);
    assert(life.release(0,management));
    assert(scheduler.claim_if(0,run,JointClaim{life,identity,execution,task,0}));
    assert(run.generation==1 && life.validate(0,execution));
    assert(!life.acquire_management(0,identity,management));
    assert(!life.begin_reclaim(0,identity,true,retirement));
    assert(scheduler.begin_stop(run,StopAction::Ready));
    assert(!scheduler.migrate(task,1));
    assert(scheduler.complete_stop_commit(run,wait,JointStop{life,execution,0}));
    assert(!life.validate(0,execution));
    assert(scheduler.migrate(task,1));
    const auto stale=execution;
    assert(scheduler.claim_if(1,run,JointClaim{life,identity,execution,task,1}));
    assert(run.generation==2 && life.validate(1,execution));
    assert(!life.release(0,stale));
    assert(!life.begin_reclaim(0,identity,true,retirement));
    assert(scheduler.begin_stop(run,StopAction::Terminal));
    assert(scheduler.complete_stop_commit(run,wait,JointStop{life,execution,1}));
    assert(scheduler.inspect(task,snapshot) && snapshot.state==TaskState::Terminal);
    assert(life.begin_reclaim(0,identity,true,retirement));
    assert(scheduler.retire(task));
    assert(life.finish_reclaim(0,retirement,true));
    assert(life.snapshot().phase==L::Phase::Empty);
    std::puts("[PASS] Joint scheduler and payload ownership; management contention preserves FIFO and generation");
}

int main() {
    joint_scheduler_ownership();
    lifecycle();
    failed_cleanup();
    concurrent();
    std::puts("[PASS] SMP process lifetime acceptance 4/4");
}
