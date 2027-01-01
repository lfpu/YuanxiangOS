#include "../../kernel/process/smp_scheduler.h"
#include <cassert>
#include <cstdio>
#include <atomic>
#include <thread>

using namespace YuanxiangOS::Process::Smp;

static void lifecycle() {
    Scheduler scheduler;
    TaskHandle task{};
    DispatchTicket first{}, second{};
    WaitTicket wait{};
    TaskSnapshot snapshot{};
    assert(!scheduler.create(0, 1, task));
    assert(!scheduler.initialize(0));
    assert(!scheduler.initialize(2));
    assert(scheduler.initialize(3));
    assert(!scheduler.initialize(3));
    assert(!scheduler.create(2, 7, task));
    assert(!scheduler.create(0, 2, task));
    assert(scheduler.create(0, 3, task));
    assert(scheduler.queued(0) == 1);
    assert(scheduler.claim(0, first));
    assert(!scheduler.claim(0, second));
    assert(!scheduler.migrate(task, 1));
    assert(!scheduler.terminate(task));
    assert(!scheduler.retire(task));
    assert(!scheduler.complete_stop(first, wait));
    auto wrong = first;
    wrong.cpu = 1;
    assert(!scheduler.begin_stop(wrong, StopAction::Ready));
    assert(scheduler.begin_stop(first, StopAction::Ready));
    assert(scheduler.inspect(task, snapshot) && snapshot.state == TaskState::Stopping);
    assert(!scheduler.claim(1, second));
    assert(!scheduler.migrate(task, 1));
    assert(!scheduler.terminate(task));
    assert(!scheduler.retire(task));
    assert(scheduler.complete_stop(first, wait));
    assert(scheduler.migrate(task, 1));
    assert(scheduler.queued(0) == 0 && scheduler.queued(1) == 1);
    assert(scheduler.claim(1, second));
    assert(second.generation != first.generation);
    assert(!scheduler.begin_stop(first, StopAction::Terminal));
    assert(!scheduler.complete_stop(first, wait));
    assert(scheduler.begin_stop(second, StopAction::Terminal));
    assert(scheduler.complete_stop(second, wait));
    assert(scheduler.retire(task));
    TaskHandle recycled{};
    assert(scheduler.create(0, 1, recycled));
    assert(recycled.slot == task.slot && recycled.generation != task.generation);
    assert(!scheduler.inspect(task, snapshot));
    assert(!scheduler.terminate(task));
    assert(!scheduler.migrate(recycled, 1));
    assert(scheduler.terminate(recycled));
    assert(scheduler.retire(recycled));
    std::puts("[PASS] Exclusive ownership, stopping barrier, migration and stale handles");
}

static void waiting() {
    Scheduler scheduler;
    assert(scheduler.initialize(3));
    TaskHandle task{};
    DispatchTicket run{};
    WaitTicket first{}, second{};
    assert(scheduler.create(0, 3, task));
    assert(scheduler.claim(0, run));
    assert(scheduler.begin_stop(run, StopAction::Blocked));
    assert(!scheduler.wake({task, 1}, 1));
    assert(scheduler.complete_stop(run, first));
    assert(first.generation == 1);
    assert(!scheduler.wake(first, 2));
    assert(scheduler.wake(first, 1));
    assert(!scheduler.wake(first, 0));
    assert(scheduler.claim(1, run));
    assert(scheduler.begin_stop(run, StopAction::Blocked));
    assert(scheduler.complete_stop(run, second));
    assert(second.generation == 2);
    assert(!scheduler.wake(first, 0));
    assert(scheduler.wake(second, 0));
    assert(scheduler.terminate(task));
    assert(scheduler.retire(task));
    assert(!scheduler.wake(second, 0));
    std::puts("[PASS] Wait generation, duplicate wake rejection and CPU affinity");
}

static void capacity_and_fifo() {
    Scheduler scheduler;
    assert(scheduler.initialize(1));
    TaskHandle tasks[TaskCapacity]{};
    for (auto& task : tasks) assert(scheduler.create(0, 1, task));
    TaskHandle extra{};
    assert(!scheduler.create(0, 1, extra));
    assert(scheduler.queued(0) == TaskCapacity);
    for (uint32_t round = 0; round < 2; ++round) {
        for (auto task : tasks) {
            DispatchTicket run{};
            WaitTicket wait{};
            assert(scheduler.claim(0, run));
            assert(same_task(run.task, task));
            assert(scheduler.begin_stop(run, round == 0 ? StopAction::Ready : StopAction::Terminal));
            assert(scheduler.complete_stop(run, wait));
        }
    }
    assert(scheduler.queued(0) == 0);
    for (auto task : tasks) assert(scheduler.retire(task));
    std::puts("[PASS] Fixed capacity and FIFO round-robin requeue");
}

static void concurrent(uint32_t count) {
    Scheduler scheduler;
    const uint32_t mask = (1u << count) - 1u;
    assert(scheduler.initialize(mask));
    TaskHandle tasks[TaskCapacity]{};
    for (uint32_t i = 0; i < TaskCapacity; ++i)
        assert(scheduler.create(i % count, mask, tasks[i]));
    std::atomic<uint32_t> occupants[TaskCapacity]{};
    std::atomic<uint64_t> updates{0};
    std::thread workers[CpuCapacity];
    constexpr uint32_t Iterations = 10000;
    for (uint32_t cpu = 0; cpu < count; ++cpu) {
        workers[cpu] = std::thread([&, cpu] {
            for (uint32_t n = 0; n < Iterations; ++n) {
                DispatchTicket run{};
                assert(scheduler.claim(cpu, run));
                assert(occupants[run.task.slot].exchange(1) == 0);
                assert(!scheduler.migrate(run.task, (cpu + 1) % count));
                assert(scheduler.begin_stop(run, StopAction::Ready));
                assert(!scheduler.terminate(run.task));
                assert(!scheduler.retire(run.task));
                ++updates;
                assert(occupants[run.task.slot].exchange(0) == 1);
                WaitTicket wait{};
                assert(scheduler.complete_stop(run, wait));
            }
        });
    }
    for (uint32_t cpu = 0; cpu < count; ++cpu) workers[cpu].join();
    assert(updates == uint64_t(count) * Iterations);
    uint32_t queued = 0;
    for (uint32_t cpu = 0; cpu < count; ++cpu) {
        queued += scheduler.queued(cpu);
        TaskHandle current{};
        assert(!scheduler.current(cpu, current));
    }
    assert(queued == TaskCapacity);
    for (uint32_t i = 0; i < TaskCapacity; ++i) {
        assert(occupants[i] == 0);
        if (count > 1) assert(scheduler.migrate(tasks[i], (i % count + 1) % count));
        assert(scheduler.terminate(tasks[i]));
        assert(scheduler.retire(tasks[i]));
    }
    std::printf("[PASS] %u concurrent CPU workers; %u exclusive dispatches\n", count, count * Iterations);
}

static void concurrent_migration() {
    Scheduler scheduler;
    constexpr uint32_t Count = 8;
    constexpr uint32_t Mask = (1u << Count) - 1u;
    constexpr uint32_t Iterations = 10000;
    assert(scheduler.initialize(Mask));
    TaskHandle tasks[TaskCapacity]{};
    for (uint32_t i = 0; i < TaskCapacity; ++i)
        assert(scheduler.create(i % Count, Mask, tasks[i]));
    std::atomic<uint32_t> occupants[TaskCapacity]{};
    std::atomic<uint32_t> completed{0};
    std::atomic<uint32_t> migrations{0};
    std::atomic<bool> start{false};
    std::thread workers[Count];
    for (uint32_t cpu = 0; cpu < Count; ++cpu) {
        workers[cpu] = std::thread([&, cpu] {
            while (!start.load()) std::this_thread::yield();
            for (uint32_t n = 0; n < Iterations; ++n) {
                DispatchTicket run{};
                while (!scheduler.claim(cpu, run)) std::this_thread::yield();
                assert(occupants[run.task.slot].exchange(1) == 0);
                assert(!scheduler.migrate(run.task, (cpu + 1) % Count));
                assert(scheduler.begin_stop(run, StopAction::Ready));
                assert(!scheduler.migrate(run.task, (cpu + 1) % Count));
                assert(occupants[run.task.slot].exchange(0) == 1);
                WaitTicket wait{};
                assert(scheduler.complete_stop(run, wait));
            }
            ++completed;
        });
    }
    std::thread balancer([&] {
        start.store(true);
        uint32_t round = 0;
        while (completed.load() != Count) {
            for (auto task : tasks) {
                TaskSnapshot snapshot{};
                assert(scheduler.inspect(task, snapshot));
                if (snapshot.state == TaskState::Ready &&
                    scheduler.migrate(task, (snapshot.cpu + 1) % Count)) ++migrations;
            }
            ++round;
            if (!(round & 63u)) std::this_thread::yield();
        }
    });
    for (auto& worker : workers) worker.join();
    balancer.join();
    assert(migrations.load() > 0);
    uint32_t total = 0;
    for (uint32_t cpu = 0; cpu < Count; ++cpu) {
        total += scheduler.queued(cpu);
        TaskHandle current{};
        assert(!scheduler.current(cpu, current));
    }
    assert(total == TaskCapacity);
    for (auto task : tasks) {
        assert(occupants[task.slot] == 0);
        assert(scheduler.terminate(task));
        assert(scheduler.retire(task));
    }
    std::printf("[PASS] Concurrent balancing: 80000 dispatches, %u successful migrations\n", migrations.load());
}

static void concurrent_wakeup() {
    Scheduler scheduler;
    constexpr uint32_t Count = 8;
    constexpr uint32_t Mask = (1u << Count) - 1u;
    constexpr uint32_t Rounds = 1000;
    assert(scheduler.initialize(Mask));
    TaskHandle task{};
    assert(scheduler.create(0, Mask, task));
    std::atomic<uint32_t> epoch{0};
    std::atomic<uint32_t> finished{0};
    std::atomic<uint32_t> accepted{0};
    WaitTicket published{};
    std::thread workers[Count];
    for (uint32_t cpu = 0; cpu < Count; ++cpu) {
        workers[cpu] = std::thread([&, cpu] {
            for (uint32_t round = 1; round <= Rounds; ++round) {
                while (epoch.load(std::memory_order_acquire) != round)
                    std::this_thread::yield();
                if (scheduler.wake(published, cpu)) ++accepted;
                finished.fetch_add(1, std::memory_order_acq_rel);
            }
        });
    }
    for (uint32_t round = 1; round <= Rounds; ++round) {
        TaskSnapshot snapshot{};
        assert(scheduler.inspect(task, snapshot));
        assert(snapshot.state == TaskState::Ready);
        DispatchTicket run{};
        assert(scheduler.claim(snapshot.cpu, run));
        assert(scheduler.begin_stop(run, StopAction::Blocked));
        WaitTicket next{};
        assert(scheduler.complete_stop(run, next));
        assert(next.generation == round);
        if (round > 1) assert(!scheduler.wake(published, 0));
        published = next;
        finished.store(0);
        accepted.store(0);
        epoch.store(round, std::memory_order_release);
        while (finished.load(std::memory_order_acquire) != Count)
            std::this_thread::yield();
        assert(accepted.load() == 1);
        assert(scheduler.inspect(task, snapshot) && snapshot.state == TaskState::Ready);
        uint32_t queued = 0;
        for (uint32_t cpu = 0; cpu < Count; ++cpu) queued += scheduler.queued(cpu);
        assert(queued == 1);
    }
    for (auto& worker : workers) worker.join();
    assert(scheduler.terminate(task));
    assert(scheduler.retire(task));
    std::puts("[PASS] 1000 blocked episodes, 8000 competing wakeups, exactly one winner per episode");
}

static void wake_terminate_race() {
    Scheduler scheduler;
    assert(scheduler.initialize(3));
    constexpr uint32_t Rounds = 1000;
    std::atomic<uint32_t> epoch{0};
    std::atomic<uint32_t> finished{0};
    std::atomic<bool> wake_ok{false};
    std::atomic<bool> terminate_ok{false};
    WaitTicket published{};
    std::thread waker([&] {
        for (uint32_t round = 1; round <= Rounds; ++round) {
            while (epoch.load(std::memory_order_acquire) != round)
                std::this_thread::yield();
            wake_ok.store(scheduler.wake(published, 1));
            finished.fetch_add(1, std::memory_order_acq_rel);
        }
    });
    std::thread terminator([&] {
        for (uint32_t round = 1; round <= Rounds; ++round) {
            while (epoch.load(std::memory_order_acquire) != round)
                std::this_thread::yield();
            terminate_ok.store(scheduler.terminate(published.task));
            finished.fetch_add(1, std::memory_order_acq_rel);
        }
    });
    uint32_t wake_wins = 0;
    for (uint32_t round = 1; round <= Rounds; ++round) {
        TaskHandle task{};
        DispatchTicket run{};
        WaitTicket wait{};
        assert(scheduler.create(0, 3, task));
        assert(scheduler.claim(0, run));
        assert(scheduler.begin_stop(run, StopAction::Blocked));
        assert(scheduler.complete_stop(run, wait));
        if (round > 1) assert(!scheduler.wake(published, 1));
        published = wait;
        finished.store(0);
        wake_ok.store(false);
        terminate_ok.store(false);
        epoch.store(round, std::memory_order_release);
        while (finished.load(std::memory_order_acquire) != 2)
            std::this_thread::yield();
        assert(terminate_ok.load());
        if (wake_ok.load()) ++wake_wins;
        TaskSnapshot snapshot{};
        assert(scheduler.inspect(task, snapshot));
        assert(snapshot.state == TaskState::Terminal && snapshot.cpu == NoCpu);
        assert(scheduler.queued(0) == 0 && scheduler.queued(1) == 0);
        assert(!scheduler.wake(wait, 1));
        assert(scheduler.retire(task));
        assert(!scheduler.inspect(task, snapshot));
    }
    waker.join();
    terminator.join();
    std::printf("[PASS] 1000 wake/terminate races; wake-first=%u terminate-first=%u; no stale queue references\n", wake_wins, Rounds - wake_wins);
}

static void cancelled_dispatch() {
    Scheduler scheduler;
    assert(scheduler.initialize(3));
    TaskHandle a,b;
    DispatchTicket first,second,third;
    WaitTicket wait;
    TaskSnapshot snapshot;
    assert(scheduler.create(0,3,a));
    assert(scheduler.create(0,3,b));
    assert(scheduler.claim(0,first));
    assert(same_task(first.task,a));
    auto wrong=first;
    wrong.cpu=1;
    assert(!scheduler.cancel_claim(wrong));
    assert(scheduler.cancel_claim(first));
    assert(!scheduler.cancel_claim(first));
    assert(scheduler.queued(0)==2);
    assert(scheduler.inspect(a,snapshot) && snapshot.state==TaskState::Ready);
    assert(scheduler.claim(0,second));
    assert(same_task(second.task,a));
    assert(second.generation!=first.generation);
    assert(!scheduler.cancel_claim(first));
    assert(scheduler.begin_stop(second,StopAction::Ready));
    assert(!scheduler.cancel_claim(second));
    assert(scheduler.complete_stop(second,wait));
    assert(scheduler.claim(0,third));
    assert(same_task(third.task,b));
    assert(scheduler.begin_stop(third,StopAction::Terminal));
    assert(scheduler.complete_stop(third,wait));
    assert(scheduler.retire(b));
    assert(scheduler.terminate(a));
    assert(scheduler.retire(a));
    std::puts("[PASS] Failed hardware activation cancels claim without losing FIFO order or accepting stale tickets");
}

static void idle_authorization() {
    Scheduler scheduler;
    TaskHandle initial{}, restricted{}, recycled{};
    DispatchTicket run{};
    WaitTicket wait{};
    TaskSnapshot snapshot{};
    assert(!scheduler.reconfigure_idle(1, 3));
    assert(scheduler.initialize(1));
    assert(!scheduler.reconfigure_idle(3, 1));
    assert(!scheduler.reconfigure_idle(1, 0));
    assert(!scheduler.reconfigure_idle(1, 2));
    assert(!scheduler.reconfigure_idle(1, UINT32_MAX));
    assert(scheduler.create(0, 1, initial));
    assert(!scheduler.reconfigure_idle(1, 3));
    assert(!scheduler.configure_initial_affinity(initial, 3));
    assert(scheduler.terminate(initial));
    assert(!scheduler.reconfigure_idle(1, 3));
    assert(scheduler.retire(initial));
    assert(scheduler.reconfigure_idle(1, 3));
    assert(scheduler.create(0, 1, restricted));
    assert(restricted.slot == initial.slot);
    assert(restricted.generation > initial.generation);
    assert(!scheduler.configure_initial_affinity(initial, 3));
    assert(!scheduler.configure_initial_affinity(restricted, 2));
    assert(!scheduler.configure_initial_affinity(restricted, 7));
    assert(scheduler.configure_initial_affinity(restricted, 3));
    assert(scheduler.migrate(restricted, 1));
    assert(scheduler.configure_initial_affinity(restricted, 2));
    assert(!scheduler.migrate(restricted, 0));
    assert(scheduler.claim(1, run));
    assert(!scheduler.reconfigure_idle(3, 1));
    assert(!scheduler.configure_initial_affinity(restricted, 3));
    assert(scheduler.begin_stop(run, StopAction::Ready));
    assert(!scheduler.configure_initial_affinity(restricted, 3));
    assert(scheduler.complete_stop(run, wait));
    assert(!scheduler.configure_initial_affinity(restricted, 3));
    assert(scheduler.terminate(restricted));
    assert(scheduler.retire(restricted));
    assert(scheduler.reconfigure_idle(3, 1));
    assert(!scheduler.create(1, 2, recycled));
    assert(!scheduler.claim(1, run));
    assert(scheduler.create(0, 1, recycled));
    assert(recycled.generation > restricted.generation);
    assert(!scheduler.inspect(restricted, snapshot));
    assert(scheduler.terminate(recycled));
    assert(scheduler.retire(recycled));
    std::puts("[PASS] Idle CPU authorization, initial affinity, revocation and preserved task generations");
}

static void metadata_publication() {
    Scheduler scheduler;
    TaskHandle task{};
    DispatchTicket run{};
    WaitTicket wait{},published{};
    unsigned commits=0;
    uint64_t payload=0;
    assert(scheduler.initialize(3));
    assert(scheduler.create(0,3,task));
    assert(scheduler.claim(0,run));
    auto stop_commit=[&](const WaitTicket& prepared) noexcept {
        published=prepared;
        payload=123;
        ++commits;
    };
    assert(!scheduler.complete_stop_commit(run,wait,stop_commit));
    assert(commits==0 && payload==0);
    assert(scheduler.begin_stop(run,StopAction::Blocked));
    assert(scheduler.complete_stop_commit(run,wait,stop_commit));
    assert(commits==1 && published.generation==wait.generation && wait.generation);
    assert(!scheduler.complete_stop_commit(run,wait,stop_commit));
    assert(commits==1);
    auto wake_commit=[&]() noexcept { payload=456; published={}; ++commits; };
    auto stale=wait;
    ++stale.generation;
    assert(!scheduler.wake_commit(stale,1,wake_commit));
    assert(commits==1 && payload==123);
    assert(!scheduler.wake_commit(wait,CpuCapacity,wake_commit));
    std::thread consumer([&]() {
        DispatchTicket next{};
        while (!scheduler.claim(1,next)) std::this_thread::yield();
        assert(payload==456 && !published.generation);
        assert(scheduler.begin_stop(next,StopAction::Terminal));
        WaitTicket terminal_wait{};
        assert(scheduler.complete_stop_commit(next,terminal_wait,[&](const WaitTicket& prepared) noexcept {
            assert(!prepared.generation);
            payload=789;
        }));
    });
    assert(scheduler.wake_commit(wait,1,wake_commit));
    consumer.join();
    assert(payload==789 && commits==2);
    assert(!scheduler.wake_commit(wait,1,wake_commit));
    assert(commits==2);
    assert(scheduler.retire(task));
    std::puts("[PASS] Stop and wake metadata commit before publication; failed commits rejected");
}

static void deferred_launch() {
    Scheduler scheduler;
    TaskHandle held{}, probe{}, recycled{};
    TaskSnapshot snapshot{};
    DispatchTicket run{};
    WaitTicket wait{};
    assert(scheduler.initialize(3));
    assert(scheduler.create_if(0, 1, held, Scheduler::AcceptCreate{}, true));
    assert(scheduler.inspect(held, snapshot));
    assert(snapshot.state == TaskState::Prepared && snapshot.cpu == NoCpu);
    assert(snapshot.dispatch_generation == 0 && snapshot.wait_generation == 0);
    assert(scheduler.queued(0) == 0);
    assert(!scheduler.claim(0, run));
    assert(!scheduler.retire(held));
    assert(!scheduler.migrate(held, 1));
    assert(!scheduler.wake({held, 1}, 0));
    assert(!scheduler.start_prepared(held, 1));
    assert(scheduler.create(0, 1, probe));
    assert(scheduler.claim(0, run) && same_task(run.task, probe));
    assert(scheduler.begin_stop(run, StopAction::Terminal));
    assert(scheduler.complete_stop(run, wait));
    assert(scheduler.retire(probe));
    assert(!scheduler.claim(0, run));
    assert(scheduler.inspect(held, snapshot) && snapshot.dispatch_generation == 0);
    assert(scheduler.start_prepared(held, 0));
    assert(!scheduler.start_prepared(held, 0));
    assert(scheduler.queued(0) == 1);
    assert(scheduler.claim(0, run) && same_task(run.task, held));
    assert(!scheduler.start_prepared(held, 0));
    assert(scheduler.begin_stop(run, StopAction::Terminal));
    assert(scheduler.complete_stop(run, wait));
    assert(scheduler.retire(held));
    assert(scheduler.create_if(0, 1, recycled, Scheduler::AcceptCreate{}, true));
    assert(recycled.slot == held.slot && recycled.generation != held.generation);
    assert(!scheduler.start_prepared(held, 0));
    assert(scheduler.terminate(recycled));
    assert(!scheduler.start_prepared(recycled, 0));
    assert(scheduler.inspect(recycled, snapshot) && snapshot.state == TaskState::Terminal);
    assert(snapshot.cpu == NoCpu && snapshot.dispatch_generation == 0);
    assert(scheduler.retire(recycled));
    assert(scheduler.queued(0) == 0 && !scheduler.claim(0, run));
    std::puts("[PASS] Deferred launch, probe isolation, one-shot start, cancellation and stale handles");
}

int main() {
    deferred_launch();
    metadata_publication();
    idle_authorization();
    lifecycle();
    cancelled_dispatch();
    waiting();
    capacity_and_fifo();
    for (uint32_t count = 1; count <= CpuCapacity; count *= 2) concurrent(count);
    concurrent_migration();
    concurrent_wakeup();
    wake_terminate_race();
    std::puts("[PASS] SMP scheduler metadata host acceptance 14/14");
}
