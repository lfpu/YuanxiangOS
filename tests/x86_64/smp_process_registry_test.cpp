#include "../../kernel/process/smp_process_registry.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <thread>

using namespace YuanxiangOS::Process::Smp;
using Registry=ProcessRegistry;
using L=ProcessLifetime;

static void lifecycle() {
    Registry registry;
    L life,other;
    L::Identity id{},other_id{};
    L::Lease retirement{};
    Registry::Reference management{},execution{};
    const TaskHandle task{0,1};
    assert(life.reserve(0,id));
    assert(!registry.publish(0,0,10,task,id,life));
    assert(!registry.acquire_pid(0,10,management));
    assert(life.publish(0,id));
    assert(!registry.publish(1,0,10,task,id,life));
    assert(!registry.publish(0,TaskCapacity,10,task,id,life));
    assert(!registry.publish(0,0,0,task,id,life));
    assert(registry.publish(0,0,10,task,id,life));
    assert(registry.contains_pid(10) && registry.count()==1);
    assert(other.reserve(0,other_id));
    assert(other.publish(0,other_id));
    assert(!registry.publish(0,1,10,TaskHandle{1,1},other_id,other));
    assert(!registry.publish(0,1,11,task,other_id,other));
    assert(!registry.publish(0,1,11,TaskHandle{1,1},id,life));
    assert(!registry.acquire_pid(1,10,management));
    assert(registry.acquire_pid(0,10,management));
    assert(management.index==0 && management.pid==10);
    assert(!registry.acquire_task(1,task,execution));
    assert(!registry.withdraw(0,0,id,true,retirement));
    assert(registry.release(0,management));
    assert(!registry.release(0,management));
    assert(registry.acquire_task(1,task,execution));
    assert(!registry.acquire_pid(0,10,management));
    assert(!registry.release(0,execution));
    assert(!registry.withdraw(0,0,id,true,retirement));
    assert(registry.release(1,execution));
    assert(!registry.withdraw(0,0,id,false,retirement));
    assert(registry.withdraw(0,0,id,true,retirement));
    assert(!registry.contains_pid(10) && registry.count()==0);
    assert(!registry.acquire_task(1,task,execution));
    assert(life.finish_reclaim(0,retirement,true));
    const auto stale=management;
    L::Identity recycled{};
    assert(life.reserve(0,recycled));
    assert(recycled.generation>id.generation);
    assert(life.publish(0,recycled));
    const TaskHandle new_task{0,2};
    assert(registry.publish(0,0,10,new_task,recycled,life));
    assert(!registry.acquire_task(1,task,execution));
    assert(!registry.withdraw(0,0,id,true,retirement));
    assert(registry.acquire_pid(0,10,management));
    assert(!registry.release(0,stale));
    assert(registry.release(0,management));
    assert(registry.withdraw(0,0,recycled,true,retirement));
    assert(life.finish_reclaim(0,retirement,false));
    assert(life.snapshot().phase==L::Phase::Quarantined);
    assert(!life.reserve(0,recycled));
    std::puts("[PASS] Registry publication, duplicate rejection, stale identities and quarantine");
}

struct Worker {
    Registry& registry;
    TaskHandle task;
    uint32_t cpu;
    std::atomic<unsigned>& occupants;
    uint64_t& payload;
    void operator()() const {
        for (unsigned n=0;n<10000;++n) {
            Registry::Reference ref{};
            while (!registry.acquire_task(cpu,task,ref)) std::this_thread::yield();
            assert(occupants.fetch_add(1)==0);
            ++payload;
            assert(occupants.fetch_sub(1)==1);
            assert(registry.release(cpu,ref));
        }
    }
};

static void concurrent() {
    Registry registry;
    L life;
    L::Identity id{};
    const TaskHandle task{0,1};
    assert(life.reserve(0,id));
    assert(life.publish(0,id));
    assert(registry.publish(0,0,20,task,id,life));
    std::atomic<unsigned> occupants{0};
    uint64_t payload=0;
    std::thread workers[CpuCapacity];
    for (uint32_t cpu=0;cpu<CpuCapacity;++cpu) workers[cpu]=std::thread(Worker{registry,task,cpu,occupants,payload});
    for (auto& worker:workers) worker.join();
    assert(payload==uint64_t(CpuCapacity)*10000 && !occupants.load());
    L::Lease retirement{};
    assert(registry.withdraw(0,0,id,true,retirement));
    assert(life.finish_reclaim(0,retirement,true));
    assert(registry.count()==0);
    std::puts("[PASS] Eight workers, 80000 generation-bound indexed payload acquisitions");
}

static void indexed_management() {
    Registry registry;
    L life;
    L::Identity identity{};
    Registry::Reference management{},execution{};
    L::Lease retirement{};
    const TaskHandle task{2,1};
    assert(life.reserve(0,identity));
    assert(!registry.acquire_index(0,3,management));
    assert(life.publish(0,identity));
    assert(registry.publish(0,3,100,task,identity,life));
    assert(!registry.acquire_index(1,3,management));
    assert(!registry.acquire_index(0,TaskCapacity,management));
    assert(!registry.acquire_index(0,2,management));
    assert(registry.acquire_index(0,3,management));
    assert(management.index==3 && management.pid==100 && same_task(management.task,task));
    assert(!registry.acquire_task(1,task,execution));
    assert(!registry.withdraw(0,3,identity,true,retirement));
    assert(registry.release(0,management));
    const auto stale=management;
    assert(registry.acquire_task(1,task,execution));
    assert(!registry.acquire_index(0,3,management));
    assert(!registry.release(0,stale));
    assert(registry.release(1,execution));
    assert(registry.withdraw(0,3,identity,true,retirement));
    assert(!registry.acquire_index(0,3,management));
    assert(life.finish_reclaim(0,retirement,true));
    assert(life.reserve(0,identity));
    assert(life.publish(0,identity));
    assert(registry.publish(0,3,101,TaskHandle{2,2},identity,life));
    assert(registry.acquire_index(0,3,management));
    assert(management.pid==101);
    assert(!registry.release(0,stale));
    assert(registry.release(0,management));
    assert(registry.withdraw(0,3,identity,true,retirement));
    assert(life.finish_reclaim(0,retirement,true));
    assert(!registry.count());
    std::puts("[PASS] Indexed management ownership, execution exclusion and recycled identity rejection");
}
int main() {
    lifecycle();
    concurrent();
    indexed_management();
    std::puts("[PASS] SMP process registry acceptance 3/3");
}
