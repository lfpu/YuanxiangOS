#include "../../kernel/process/smp_service_request.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <thread>

using namespace YuanxiangOS::Process::Smp;
using Q=ServiceRequests;

static void lifecycle() {
    Q queue;
    const TaskHandle task{0,1};
    const DispatchTicket dispatch{task,1,1};
    const WaitTicket wait{task,1};
    uint8_t data[]={65,66,67};
    Q::Ticket ticket{};
    Q::Request request{};
    int32_t result=0;
    assert(!queue.reserve(0,100,dispatch,Q::Operation::LogWrite,data,3,ticket));
    assert(!queue.reserve(2,100,dispatch,Q::Operation::LogWrite,data,3,ticket));
    assert(!queue.reserve(1,0,dispatch,Q::Operation::LogWrite,data,3,ticket));
    assert(!queue.reserve(1,100,dispatch,Q::Operation::LogWrite,nullptr,3,ticket));
    assert(!queue.reserve(1,100,dispatch,Q::Operation::LogWrite,data,Q::MaxBytes+1,ticket));
    assert(!queue.reserve(1,100,dispatch,static_cast<Q::Operation>(99),data,3,ticket));
    assert(queue.reserve(1,100,dispatch,Q::Operation::LogWrite,data,3,ticket));
    assert(queue.occupied(task));
    data[0]=90;
    assert(!queue.reserve(1,100,dispatch,Q::Operation::LogWrite,data,3,ticket));
    assert(!queue.claim(0,request));
    assert(!queue.publish(1,ticket,wait,false));
    assert(!queue.publish(2,ticket,wait,true));
    assert(!queue.publish(1,ticket,WaitTicket{TaskHandle{0,2},1},true));
    assert(!queue.publish(1,ticket,WaitTicket{task,0},true));
    assert(queue.publish(1,ticket,wait,true));
    assert(!queue.publish(1,ticket,wait,true));
    assert(!queue.abort_reserved(1,ticket));
    assert(!queue.claim(1,request));
    assert(queue.claim(0,request));
    assert(request.pid==100 && request.source==1 && request.bytes==3);
    assert(request.data[0]==65 && request.data[2]==67);
    assert(request.wait.generation==1 && same_task(request.wait.task,task));
    assert(!queue.claim(0,request));
    assert(!queue.cancel_pending(0,ticket,true));
    assert(!queue.complete(1,ticket,3));
    assert(!queue.complete(0,ticket,4));
    assert(queue.complete(0,ticket,2));
    assert(!queue.complete(0,ticket,3));
    assert(queue.completed(0,ticket,request,result) && result==2);
    assert(!queue.retire(0,ticket,false));
    assert(!queue.retire(1,ticket,true));
    assert(queue.retire(0,ticket,true));
    assert(!queue.occupied(task));
    assert(!queue.completed(0,ticket,request,result));
    std::puts("[PASS] Bounded copy, ownership, departure, exactly-once service and partial result");
}

static void reuse_and_cancel() {
    Q queue;
    uint8_t data=65;
    Q::Ticket old{},next{};
    Q::Request request{};
    const DispatchTicket a{TaskHandle{0,1},1,1};
    const DispatchTicket b{TaskHandle{0,2},1,1};
    assert(queue.reserve(1,100,a,Q::Operation::LogWrite,&data,1,old));
    assert(!queue.abort_reserved(2,old));
    assert(queue.abort_reserved(1,old));
    assert(queue.reserve(1,101,b,Q::Operation::LogWrite,&data,1,next));
    assert(next.sequence>old.sequence);
    assert(!queue.publish(1,old,WaitTicket{a.task,1},true));
    assert(!queue.abort_reserved(1,old));
    assert(queue.publish(1,next,WaitTicket{b.task,1},true));
    assert(!queue.cancel_pending(0,next,false));
    assert(!queue.cancel_pending(1,next,true));
    assert(queue.cancel_pending(0,next,true));
    assert(!queue.claim(0,request));
    assert(!queue.occupied(b.task));
    const auto stale=next;
    assert(queue.reserve(1,101,DispatchTicket{b.task,1,2},Q::Operation::LogWrite,&data,1,next));
    assert(next.sequence>stale.sequence);
    assert(!queue.cancel_pending(0,stale,true));
    assert(queue.publish(1,next,WaitTicket{b.task,2},true));
    assert(queue.claim(0,request));
    assert(!queue.complete(0,stale,1));
    assert(queue.complete(0,next,-1));
    assert(queue.retire(0,next,true));
    std::puts("[PASS] Lifetime reuse, stale request rejection and terminal cancellation");
}

static void concurrent() {
    Q queue;
    constexpr uint32_t Rounds=10000;
    std::atomic<uint32_t> finished{0};
    std::thread workers[CpuCapacity-1];
    for (uint32_t cpu=1;cpu<CpuCapacity;++cpu) {
        workers[cpu-1]=std::thread([&,cpu] {
            const TaskHandle task{cpu,1};
            for (uint32_t round=1;round<=Rounds;++round) {
                Q::Ticket ticket{};
                const uint8_t data=static_cast<uint8_t>(cpu);
                assert(queue.reserve(cpu,cpu+100,DispatchTicket{task,cpu,round},Q::Operation::LogWrite,&data,1,ticket));
                assert(queue.publish(cpu,ticket,WaitTicket{task,round},true));
                while (queue.occupied(task)) std::this_thread::yield();
            }
            finished.fetch_add(1);
        });
    }
    uint32_t total=0;
    uint32_t counts[CpuCapacity]{};
    while (finished.load()!=CpuCapacity-1) {
        Q::Request request{};
        if (!queue.claim(0,request)) {
            std::this_thread::yield();
            continue;
        }
        const auto cpu=request.source;
        assert(cpu>0 && cpu<CpuCapacity);
        assert(request.pid==cpu+100 && request.bytes==1 && request.data[0]==cpu);
        assert(request.dispatch.generation==++counts[cpu]);
        assert(request.wait.generation==counts[cpu]);
        assert(queue.complete(0,request.ticket,1));
        int32_t result=0;
        Q::Request completed{};
        assert(queue.completed(0,request.ticket,completed,result) && result==1);
        assert(queue.retire(0,request.ticket,true));
        ++total;
    }
    for (auto& worker:workers) worker.join();
    assert(total==(CpuCapacity-1)*Rounds);
    for (uint32_t cpu=1;cpu<CpuCapacity;++cpu) assert(counts[cpu]==Rounds);
    std::printf("[PASS] %u concurrent AP requests, one BSP consumer, no duplicate service\n",total);
}

static void unresolved_completion() {
    Q queue;
    Scheduler scheduler;
    assert(scheduler.initialize(3));
    TaskHandle task{};
    assert(scheduler.create(1,2,task));
    DispatchTicket dispatch{};
    assert(scheduler.claim(1,dispatch));
    const uint8_t data[]={65,66,67,68};
    Q::Ticket ticket{},replacement{};
    Q::Request request{};
    assert(queue.reserve(1,100,dispatch,Q::Operation::LogWrite,data,4,ticket));
    const DispatchTicket recycled{TaskHandle{task.slot,task.generation+1},1,1};
    assert(queue.occupied(task));
    assert(!queue.reserve(1,101,recycled,Q::Operation::LogWrite,data,4,replacement));
    assert(!queue.claim(0,request));
    assert(scheduler.begin_stop(dispatch,StopAction::Blocked));
    WaitTicket wait{};
    assert(scheduler.complete_stop(dispatch,wait));
    assert(!queue.publish(1,ticket,wait,false));
    assert(queue.occupied(task));
    assert(queue.publish(1,ticket,wait,true));
    assert(queue.occupied(task));
    assert(!queue.reserve(1,101,recycled,Q::Operation::LogWrite,data,4,replacement));
    assert(queue.claim(0,request));
    assert(queue.occupied(task));
    assert(!queue.cancel_pending(0,ticket,true));
    assert(!queue.retire(0,ticket,true));
    // Model a completed service with externally visible side effects.
    unsigned side_effects=1;
    assert(queue.complete(0,ticket,3));
    const WaitTicket stale{task,wait.generation+1};
    assert(!scheduler.wake(stale,1));
    assert(!scheduler.wake(wait,0));
    assert(!queue.retire(0,ticket,false));
    assert(queue.occupied(task));
    assert(!queue.claim(0,request));
    assert(!queue.complete(0,ticket,4));
    assert(!queue.cancel_pending(0,ticket,true));
    assert(!queue.reserve(1,101,recycled,Q::Operation::LogWrite,data,4,replacement));
    int32_t result=0;
    assert(queue.completed(0,ticket,request,result) && result==3);
    // Retry only the generation-bound wake, never the service operation.
    assert(scheduler.wake(request.wait,1));
    assert(!scheduler.wake(request.wait,1));
    assert(queue.retire(0,ticket,true));
    assert(!queue.occupied(task) && side_effects==1);
    assert(scheduler.terminate(task));
    assert(scheduler.retire(task));
    TaskHandle next{};
    assert(scheduler.create(1,2,next));
    assert(next.slot==task.slot && next.generation>task.generation);
    assert(scheduler.claim(1,dispatch));
    assert(queue.reserve(1,101,dispatch,Q::Operation::LogWrite,data,4,replacement));
    assert(!queue.complete(0,ticket,3));
    assert(!queue.retire(0,ticket,true));
    assert(!queue.publish(1,ticket,wait,true));
    assert(queue.abort_reserved(1,replacement));
    assert(scheduler.begin_stop(dispatch,StopAction::Terminal));
    assert(scheduler.complete_stop(dispatch,wait));
    assert(scheduler.retire(next));
    std::puts("[PASS] Unresolved completion retains request identity; failed wake never repeats service");
}

int main() {
    lifecycle();
    reuse_and_cancel();
    concurrent();
    unresolved_completion();
    std::puts("[PASS] SMP service request acceptance 4/4");
}
