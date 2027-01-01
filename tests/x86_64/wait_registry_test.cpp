#include "../../kernel/process/wait_registry.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>

using namespace YuanxiangOS::Process::Smp;
using W=WaitRegistry;
constexpr W::Key TtyKey{W::Source::Tty,10,10};
constexpr uint32_t Readable=1;
constexpr uint32_t Writable=2;
constexpr uint32_t Hangup=4;

static void registration_windows() {
    W registry;
    const TaskHandle task{0,1};
    const DispatchTicket dispatch{task,0,1};
    const WaitTicket wait{task,1};
    W::Ticket ticket{};
    W::Record record{};
    // An event before registration must be handled by the caller's
    // final level-triggered readiness check, not a stale notification.
    assert(registry.notify(TtyKey,Readable)==0);
    assert(registry.arm(0,100,dispatch,TtyKey,Readable|Hangup,20,100,ticket));
    assert(registry.occupied(task));
    assert(!registry.inspect(task.slot,record));
    assert(!registry.arm(0,100,dispatch,TtyKey,Readable,20,100,ticket));
    assert(registry.notify(TtyKey,Writable)==0);
    assert(registry.notify(W::Key{W::Source::Tty,10,11},Readable)==0);
    assert(registry.notify(TtyKey,Readable)==1);
    assert(!registry.commit_blocked(1,ticket,wait));
    assert(!registry.commit_blocked(0,ticket,WaitTicket{task,0}));
    assert(registry.commit_blocked(0,ticket,wait));
    assert(registry.inspect(task.slot,record) && record.notified);
    assert(registry.consume_hint(0,ticket));
    assert(registry.inspect(task.slot,record) && !record.notified);
    assert(registry.notify(TtyKey,Hangup)==1);
    assert(registry.inspect(task.slot,record) && record.notified);
    assert(registry.begin_completion(0,ticket,wait));
    assert(!registry.begin_completion(0,ticket,wait));
    assert(!registry.cancel_terminal(0,task,true));
    assert(registry.finish_completion(0,ticket,false));
    assert(registry.inspect(task.slot,record) && record.notified);
    assert(registry.begin_completion(0,ticket,wait));
    assert(registry.finish_completion(0,ticket,true));
    assert(!registry.occupied(task));
    assert(!registry.finish_completion(0,ticket,true));
    std::puts("[PASS] Armed notification retention, event filtering and completion ownership");
}

static void validation_and_reuse() {
    W registry;
    const TaskHandle task{0,1};
    const DispatchTicket dispatch{task,0,1};
    W::Ticket first{},next{};
    W::Record record{};
    assert(!registry.arm(1,100,dispatch,TtyKey,Readable,0,10,first));
    assert(!registry.arm(0,0,dispatch,TtyKey,Readable,0,10,first));
    assert(!registry.arm(0,100,dispatch,TtyKey,0,0,10,first));
    assert(!registry.arm(0,100,dispatch,TtyKey,Readable,0,0x80000000u,first));
    assert(!registry.arm(0,100,dispatch,W::Key{W::Source::Tty,10,0},Readable,0,10,first));
    assert(registry.arm(0,100,dispatch,TtyKey,Readable,0,10,first));
    assert(!registry.cancel_arm(1,first));
    assert(registry.cancel_arm(0,first));
    assert(!registry.occupied(task));
    const TaskHandle recycled{0,2};
    const DispatchTicket new_dispatch{recycled,0,1};
    const W::Key new_key{W::Source::Tty,11,11};
    assert(registry.arm(0,101,new_dispatch,new_key,Readable,0,10,next));
    assert(next.sequence>first.sequence);
    assert(!registry.cancel_arm(0,first));
    assert(!registry.cancel_terminal(0,task,true));
    assert(!registry.cancel_terminal(1,recycled,true));
    assert(!registry.cancel_terminal(0,recycled,false));
    assert(registry.notify(TtyKey,Readable)==0);
    assert(registry.commit_blocked(0,next,WaitTicket{recycled,1}));
    assert(registry.inspect(recycled.slot,record) && !record.notified);
    assert(!registry.begin_completion(0,first,WaitTicket{task,1}));
    assert(!registry.begin_completion(0,next,WaitTicket{recycled,2}));
    assert(registry.cancel_terminal(0,recycled,true));
    assert(!registry.occupied(recycled));
    assert(registry.cancel_terminal(0,recycled,true));
    std::puts("[PASS] Invalid identities, cancellation, endpoint and task generation reuse");
}

static void deadlines() {
    W::Record record{};
    record.start=0xfffffff0u;
    record.duration=32;
    assert(!W::expired(record,0xfffffff0u));
    assert(!W::expired(record,0x0fu));
    assert(W::expired(record,0x10u));
    assert(W::expired(record,0x11u));
    record.duration=0;
    assert(!W::expired(record,0xffffffffu));
    record.start=100;
    record.duration=20;
    assert(!W::expired(record,119));
    assert(W::expired(record,120));
    std::puts("[PASS] Deadline boundary, infinite wait and tick wraparound");
}

static void wake_snapshots() {
    W registry;
    const TaskHandle a{0,1}, b{1,1}, c{2,1};
    const W::Key timer{W::Source::Timer,100,1};
    W::Ticket ta,tb,tc;
    auto s=registry.wake_snapshot(0);
    assert(!s.blocked && !s.has_deadline && !s.immediate());
    assert(registry.arm(0,100,DispatchTicket{a,0,1},timer,1,0xfffffff0u,32,ta));
    s=registry.wake_snapshot(0);
    assert(s.transitional==1 && s.immediate());
    assert(registry.commit_blocked(0,ta,WaitTicket{a,1}));
    assert(registry.arm(0,101,DispatchTicket{b,0,1},TtyKey,1,0xfffffff0u,64,tb));
    assert(registry.commit_blocked(0,tb,WaitTicket{b,1}));
    const W::Key worker{W::Source::Worker,102,1};
    assert(registry.arm(0,102,DispatchTicket{c,0,1},worker,1,0,0,tc));
    assert(registry.commit_blocked(0,tc,WaitTicket{c,1}));
    s=registry.wake_snapshot(0);
    assert(s.blocked==3 && s.has_deadline && s.remaining_ticks==16 && !s.immediate());
    assert(registry.notify(timer,1)==1);
    assert(!registry.wake_snapshot(0).immediate());
    assert(registry.notify(TtyKey,1)==1);
    s=registry.wake_snapshot(0);
    assert(s.notified==1 && s.immediate());
    assert(registry.consume_hint(0,tb));
    assert(registry.wake_snapshot(0x0fu).remaining_ticks==1);
    assert(registry.wake_snapshot(0x10u).immediate());
    assert(registry.begin_completion(0,ta,WaitTicket{a,1}));
    assert(registry.wake_snapshot(0x10u).transitional==1);
    assert(registry.finish_completion(0,ta,true));
    s=registry.wake_snapshot(0x10u);
    assert(s.remaining_ticks==32 && !s.immediate());
    assert(registry.cancel_terminal(0,b,true));
    s=registry.wake_snapshot(0x10u);
    assert(s.blocked==1 && !s.has_deadline && !s.immediate());
    assert(registry.notify(worker,1)==1);
    assert(registry.wake_snapshot(0x10u).immediate());
    assert(registry.cancel_terminal(0,c,true));
    assert(!registry.wake_snapshot(0x10u).immediate());
    std::puts("[PASS] Earliest wake deadline, wraparound, notification and cancellation snapshots");
}

struct BlockCommit {
    W& registry;
    W::Ticket ticket;
    void operator()(const WaitTicket& prepared) const noexcept {
        assert(registry.commit_blocked(0,ticket,prepared));
    }
};

struct WakeCommit {
    unsigned& count;
    void operator()() const noexcept { ++count; }
};

static void scheduler_integration() {
    Scheduler scheduler;
    W registry;
    TaskHandle task{};
    DispatchTicket dispatch{};
    WaitTicket wait{};
    W::Ticket ticket{};
    W::Record record{};
    assert(scheduler.initialize(1));
    assert(scheduler.create(0,1,task));
    assert(scheduler.claim(0,dispatch));
    assert(registry.arm(0,100,dispatch,TtyKey,Readable,100,20,ticket));
    assert(scheduler.begin_stop(dispatch,StopAction::Blocked));
    assert(registry.notify(TtyKey,Readable)==1);
    assert(!scheduler.wake(WaitTicket{task,1},0));
    assert(scheduler.complete_stop_commit(dispatch,wait,BlockCommit{registry,ticket}));
    assert(registry.inspect(task.slot,record));
    assert(record.notified && record.wait.generation==wait.generation);
    assert(W::expired(record,120));
    assert(registry.begin_completion(0,ticket,wait));
    unsigned commits=0;
    assert(scheduler.wake_commit(wait,0,WakeCommit{commits}));
    assert(registry.finish_completion(0,ticket,true));
    assert(!scheduler.wake_commit(wait,0,WakeCommit{commits}));
    assert(commits==1 && !registry.occupied(task));
    assert(scheduler.claim(0,dispatch));
    W::Ticket second{};
    assert(registry.arm(0,100,dispatch,TtyKey,Readable,130,20,second));
    assert(scheduler.begin_stop(dispatch,StopAction::Blocked));
    assert(scheduler.complete_stop_commit(dispatch,wait,BlockCommit{registry,second}));
    assert(!registry.cancel_terminal(0,task,false));
    assert(scheduler.terminate(task));
    assert(registry.cancel_terminal(0,task,true));
    assert(scheduler.retire(task));
    assert(registry.notify(TtyKey,Readable)==0);
    assert(!registry.begin_completion(0,second,wait));
    std::puts("[PASS] Scheduler stop/wake publication and terminal cleanup");
}

struct ConcurrentFixture {
    static constexpr uint32_t Rounds=1000;
    W registry;
    TaskHandle task{0,1};
    W::Ticket ticket{};
    std::atomic<uint32_t> epoch{0},done{0},attempts{0},winners{0};

    void worker() {
        for (uint32_t round=1;round<=Rounds;++round) {
            while (epoch.load(std::memory_order_acquire)!=round) std::this_thread::yield();
            registry.notify(TtyKey,Readable);
            attempts.fetch_add(1);
            if (registry.begin_completion(0,ticket,WaitTicket{task,round})) winners.fetch_add(1);
            done.fetch_add(1,std::memory_order_acq_rel);
        }
    }

    void execute() {
        std::thread workers[CpuCapacity];
        for (auto& thread:workers) thread=std::thread(&ConcurrentFixture::worker,this);
        for (uint32_t round=1;round<=Rounds;++round) {
            assert(registry.arm(0,100,DispatchTicket{task,0,round},TtyKey,Readable,round,10,ticket));
            assert(registry.commit_blocked(0,ticket,WaitTicket{task,round}));
            epoch.store(round,std::memory_order_release);
            while (done.load(std::memory_order_acquire)!=round*CpuCapacity) std::this_thread::yield();
            assert(winners.load()==round);
            assert(registry.finish_completion(0,ticket,true));
            assert(!registry.occupied(task));
        }
        for (auto& thread:workers) thread.join();
        assert(attempts.load()==Rounds*CpuCapacity);
        std::printf("[PASS] %u competing notifications and completion claims; %u unique winners\n",attempts.load(),winners.load());
    }
};

static void concurrent_notifications() {
    ConcurrentFixture fixture;
    fixture.execute();
}

int main() {
    registration_windows();
    validation_and_reuse();
    deadlines();
    scheduler_integration();
    concurrent_notifications();
    wake_snapshots();
    std::puts("[PASS] Wait registry acceptance 6/6");
    return 0;
}
