#ifndef YUANXIANGOS_PROCESS_SMP_SCHEDULER_H
#define YUANXIANGOS_PROCESS_SMP_SCHEDULER_H

#include <stdint.h>
#include "../sync/spinlock.h"
#include "../platform/cpu_runtime_table.h"

namespace YuanxiangOS::Process::Smp {

constexpr uint32_t CpuCapacity = Platform::CpuRuntime::MaxRuntimeCpus;
constexpr uint32_t TaskCapacity = 16;
constexpr uint32_t NoCpu = UINT32_MAX;

enum class TaskState : uint8_t { Empty, Ready, Running, Stopping, Blocked, Terminal, Prepared };
enum class StopAction : uint8_t { Ready, Blocked, Terminal };

struct TaskHandle {
    uint32_t slot;
    uint64_t generation;
};

constexpr bool same_task(TaskHandle a, TaskHandle b) noexcept {
    return a.slot == b.slot && a.generation == b.generation;
}

struct DispatchTicket {
    TaskHandle task;
    uint32_t cpu;
    uint64_t generation;
};

struct WaitTicket {
    TaskHandle task;
    uint64_t generation;
};

struct TaskSnapshot {
    TaskHandle task;
    TaskState state;
    uint32_t cpu;
    uint32_t affinity;
    uint64_t dispatch_generation;
    uint64_t wait_generation;
};

// Metadata only. No allocator, callbacks, hardware switches or waits under lock.
// Callers must provide local IRQ exclusion before integration with IRQ paths.
class Scheduler {
public:
    constexpr Scheduler() noexcept = default;
    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;

    bool initialize(uint32_t online_mask) noexcept {
        Sync::SpinGuard guard(lock_);
        if (initialized_ || !(online_mask & 1u) ||
            (online_mask & ~((1u << CpuCapacity) - 1u))) return false;
        online_ = online_mask;
        initialized_ = true;
        return true;
    }

    // Change the authorized CPU set only while every task slot is empty.
    // Preserve lifetime generations across authorization changes. CPU
    // discovery alone must never invoke this operation.
    bool reconfigure_idle(uint32_t expected, uint32_t replacement) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!initialized_ || online_ != expected || !(replacement & 1u) ||
            (replacement & ~((1u << CpuCapacity) - 1u))) return false;
        for (const auto& task : tasks_)
            if (task.state != TaskState::Empty) return false;
        for (uint32_t id = 0; id < CpuCapacity; ++id)
            if (queues_[id].count || running_[id].generation) return false;
        online_ = replacement;
        return true;
    }

    bool create(uint32_t cpu, uint32_t affinity, TaskHandle& result) noexcept {
        return create_if(cpu,affinity,result,AcceptCreate{});
    }

    struct AcceptCreate {
        bool operator()(TaskHandle) const noexcept { return true; }
    };

    // Publish external identity before making the task runnable. A failed
    // callback must leave the external index unchanged. No scheduler
    // reentry, resource allocation or blocking operation is permitted.
    template<class Publish>
    bool create_if(uint32_t cpu,uint32_t affinity,TaskHandle& result,Publish publish,bool deferred=false) noexcept {
        static_assert(noexcept(publish(TaskHandle{})), "Create callback must be noexcept");
        Sync::SpinGuard guard(lock_);
        if (!allowed(cpu, affinity) || queues_[cpu].count >= TaskCapacity) return false;
        for (uint32_t i = 0; i < TaskCapacity; ++i) {
            auto& task = tasks_[i];
            if (task.state != TaskState::Empty || task.generation == UINT64_MAX) continue;
            const TaskHandle prepared{i,task.generation+1};
            if (!publish(prepared)) return false;
            // All remaining operations are infallible.
            ++task.generation;
            task.dispatch_generation = 0;
            task.wait_generation = 0;
            task.state = deferred ? TaskState::Prepared : TaskState::Ready;
            task.cpu = deferred ? NoCpu : cpu;
            task.affinity = affinity;
            result = {i, task.generation};
            if (!deferred) push(cpu, result);
            return true;
        }
        return false;
    }

    // Explicit one-shot launch of an initialized but undispatched task.
    bool start_prepared(TaskHandle handle, uint32_t cpu) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* task = lookup(handle);
        if (!task || task->state != TaskState::Prepared || task->cpu != NoCpu ||
            task->dispatch_generation || task->wait_generation ||
            !allowed(cpu, task->affinity) || queues_[cpu].count >= TaskCapacity) return false;
        task->cpu = cpu;
        task->state = TaskState::Ready;
        push(cpu, handle);
        return true;
    }

    bool claim(uint32_t cpu, DispatchTicket& result) noexcept {
        return claim_if(cpu,result,AcceptClaim{});
    }

    struct AcceptClaim {
        bool operator()(TaskHandle) const noexcept { return true; }
    };

    // Acquire external payload ownership before publishing Running.
    // The callback may acquire the lifetime metadata lock, but must not
    // block, access devices or recursively call the scheduler. A rejected
    // callback must leave external ownership and queue state unchanged.
    template<class Acquire>
    bool claim_if(uint32_t cpu,DispatchTicket& result,Acquire acquire) noexcept {
        static_assert(noexcept(acquire(TaskHandle{})), "Claim callback must be noexcept");
        Sync::SpinGuard guard(lock_);
        if (!online(cpu) || running_[cpu].generation || !queues_[cpu].count) return false;
        const auto handle = queues_[cpu].items[0];
        auto* task = lookup(handle);
        if (!task || task->state != TaskState::Ready || task->cpu != cpu ||
            task->dispatch_generation == UINT64_MAX) return false;
        if (!acquire(handle)) return false;
        // All validations are complete. Publication cannot fail below.
        erase(cpu, 0);
        task->state = TaskState::Running;
        ++task->dispatch_generation;
        running_[cpu] = handle;
        result = {handle, cpu, task->dispatch_generation};
        return true;
    }

    // Cancel a claimed dispatch before entering hardware execution.
    // Caller must prove no user instruction, task stack or CR3 ownership
    // remains active. Preserve FIFO position on a failed activation.
    bool cancel_claim(const DispatchTicket& ticket) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* task = owned(ticket, TaskState::Running);
        if (!task || queues_[ticket.cpu].count >= TaskCapacity) return false;
        auto& queue = queues_[ticket.cpu];
        for (uint32_t i = queue.count; i > 0; --i)
            queue.items[i] = queue.items[i-1];
        queue.items[0] = ticket.task;
        ++queue.count;
        task->state = TaskState::Ready;
        running_[ticket.cpu] = {};
        return true;
    }

    bool begin_stop(const DispatchTicket& ticket, StopAction action) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* task = owned(ticket, TaskState::Running);
        if (!task || (action != StopAction::Ready && action != StopAction::Blocked &&
                      action != StopAction::Terminal)) return false;
        if (action == StopAction::Blocked && task->wait_generation == UINT64_MAX) return false;
        task->action = action;
        task->state = TaskState::Stopping;
        return true;
    }

    // Owner must first save context, leave old CR3 and leave the private stack.
    bool complete_stop(const DispatchTicket& ticket, WaitTicket& wait) noexcept {
        return complete_stop_commit(ticket,wait,[](const WaitTicket&) noexcept {});
    }

    // Commit process-local metadata after validation but before publication.
    // The trusted callback must be bounded and noexcept. It may release
    // payload ownership under the Scheduler -> Registry -> Lifetime lock
    // order, but must never recursively enter this scheduler, perform
    // resource operations or wait for another task to make progress.
    template<class Commit>
    bool complete_stop_commit(const DispatchTicket& ticket, WaitTicket& wait, Commit commit) noexcept {
        static_assert(noexcept(commit(wait)), "Stop commit must be noexcept");
        Sync::SpinGuard guard(lock_);
        auto* task = owned(ticket, TaskState::Stopping);
        if (!task) return false;
        if (task->action == StopAction::Ready && queues_[ticket.cpu].count >= TaskCapacity) return false;
        WaitTicket prepared{};
        if (task->action == StopAction::Blocked) {
            if (task->wait_generation==UINT64_MAX) return false;
            prepared={ticket.task,task->wait_generation+1};
        }
        // No fallible operation is permitted after the commit callback.
        commit(prepared);
        wait=prepared;
        if (task->action == StopAction::Ready) {
            task->state = TaskState::Ready;
            push(ticket.cpu, ticket.task);
        } else if (task->action == StopAction::Blocked) {
            ++task->wait_generation;
            task->state = TaskState::Blocked;
            task->cpu = NoCpu;
            // The generation-bound wait ticket was committed before publication.
        } else {
            task->state = TaskState::Terminal;
            task->cpu = NoCpu;
        }
        running_[ticket.cpu] = {};
        return true;
    }

    // Trusted launch-policy operation for an undispatched task only.
    // Neither a running task nor a previously dispatched task may have
    // its execution authority expanded through this interface.
    bool configure_initial_affinity(TaskHandle handle, uint32_t affinity) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* task = lookup(handle);
        if (!task || task->state != TaskState::Ready || task->dispatch_generation ||
            task->wait_generation || !allowed(task->cpu, affinity) ||
            find_in_queue(task->cpu, handle) == TaskCapacity) return false;
        task->affinity = affinity;
        return true;
    }

    // Atomically move a queued task between CPU queues. Running and
    // Stopping tasks retain exclusive ownership until complete_stop.
    bool migrate(TaskHandle handle, uint32_t destination) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* task = lookup(handle);
        if (!task || task->state != TaskState::Ready || task->cpu == destination ||
            !allowed(destination, task->affinity) || queues_[destination].count >= TaskCapacity) return false;
        const uint32_t source = task->cpu;
        const uint32_t position = find_in_queue(source, handle);
        if (position == TaskCapacity) return false;
        erase(source, position);
        task->cpu = destination;
        push(destination, handle);
        return true;
    }

    // Match both the task lifetime and the specific blocked episode.
    // Event registration and lost-wakeup prevention remain external.
    bool wake(const WaitTicket& ticket, uint32_t cpu) noexcept {
        return wake_commit(ticket,cpu,[]() noexcept {});
    }

    // Commit the wake result and invalidate the process-local wait ticket
    // before the task becomes visible in the destination ready queue.
    template<class Commit>
    bool wake_commit(const WaitTicket& ticket, uint32_t cpu, Commit commit) noexcept {
        static_assert(noexcept(commit()), "Wake commit must be noexcept");
        Sync::SpinGuard guard(lock_);
        auto* task = lookup(ticket.task);
        if (!task || task->state != TaskState::Blocked || !ticket.generation ||
            task->wait_generation != ticket.generation || !allowed(cpu, task->affinity) ||
            queues_[cpu].count >= TaskCapacity) return false;
        commit();
        task->cpu = cpu;
        task->state = TaskState::Ready;
        push(cpu, ticket.task);
        return true;
    }

    bool terminate(TaskHandle handle) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* task = lookup(handle);
        if (!task || (task->state != TaskState::Ready && task->state != TaskState::Blocked &&
                      task->state != TaskState::Prepared)) return false;
        if (task->state == TaskState::Ready) {
            const uint32_t position = find_in_queue(task->cpu, handle);
            if (position == TaskCapacity) return false;
            erase(task->cpu, position);
        }
        task->state = TaskState::Terminal;
        task->cpu = NoCpu;
        return true;
    }

    // Metadata retirement only. The caller must separately prove all
    // external references and process-owned resources have been released.
    bool retire(TaskHandle handle) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* task = lookup(handle);
        if (!task || task->state != TaskState::Terminal || task->cpu != NoCpu) return false;
        task->state = TaskState::Empty;
        task->affinity = 0;
        return true;
    }

    bool inspect(TaskHandle handle, TaskSnapshot& result) noexcept {
        Sync::SpinGuard guard(lock_);
        const auto* task = lookup(handle);
        if (!task) return false;
        result = {handle, task->state, task->cpu, task->affinity,
                  task->dispatch_generation, task->wait_generation};
        return true;
    }

    bool current(uint32_t cpu, TaskHandle& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!online(cpu) || !running_[cpu].generation) return false;
        result = running_[cpu];
        return true;
    }

    uint32_t queued(uint32_t cpu) noexcept {
        Sync::SpinGuard guard(lock_);
        return online(cpu) ? queues_[cpu].count : 0;
    }

private:
    struct Task {
        uint64_t generation = 0;
        uint64_t dispatch_generation = 0;
        uint64_t wait_generation = 0;
        TaskState state = TaskState::Empty;
        StopAction action = StopAction::Ready;
        uint32_t cpu = NoCpu;
        uint32_t affinity = 0;
    };
    struct Queue {
        TaskHandle items[TaskCapacity]{};
        uint32_t count = 0;
    };
    bool online(uint32_t cpu) const noexcept {
        return initialized_ && cpu < CpuCapacity && (online_ & (1u << cpu));
    }
    bool allowed(uint32_t cpu, uint32_t affinity) const noexcept {
        return online(cpu) && !(affinity & ~online_) && (affinity & (1u << cpu));
    }
    Task* lookup(TaskHandle handle) noexcept {
        if (handle.slot >= TaskCapacity || !handle.generation) return nullptr;
        auto& task = tasks_[handle.slot];
        return task.state != TaskState::Empty && task.generation == handle.generation ? &task : nullptr;
    }
    Task* owned(const DispatchTicket& ticket, TaskState expected) noexcept {
        if (!online(ticket.cpu) || !ticket.generation ||
            !same_task(running_[ticket.cpu], ticket.task)) return nullptr;
        auto* task = lookup(ticket.task);
        return task && task->state == expected && task->cpu == ticket.cpu &&
            task->dispatch_generation == ticket.generation ? task : nullptr;
    }
    void push(uint32_t cpu, TaskHandle handle) noexcept {
        auto& queue = queues_[cpu];
        queue.items[queue.count++] = handle;
    }
    void erase(uint32_t cpu, uint32_t position) noexcept {
        auto& queue = queues_[cpu];
        for (uint32_t i = position + 1; i < queue.count; ++i)
            queue.items[i - 1] = queue.items[i];
        queue.items[--queue.count] = {};
    }
    uint32_t find_in_queue(uint32_t cpu, TaskHandle handle) const noexcept {
        if (!online(cpu)) return TaskCapacity;
        const auto& queue = queues_[cpu];
        for (uint32_t i = 0; i < queue.count; ++i)
            if (same_task(queue.items[i], handle)) return i;
        return TaskCapacity;
    }
    Sync::SpinLock lock_;
    Task tasks_[TaskCapacity]{};
    Queue queues_[CpuCapacity]{};
    TaskHandle running_[CpuCapacity]{};
    uint32_t online_ = 0;
    bool initialized_ = false;
};

}
#endif
