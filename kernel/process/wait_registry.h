#ifndef YUANXIANGOS_PROCESS_WAIT_REGISTRY_H
#define YUANXIANGOS_PROCESS_WAIT_REGISTRY_H

#include "smp_scheduler.h"

namespace YuanxiangOS::Process::Smp {

// Fixed-capacity wait metadata, independent of mutable process payloads.
// Notifications are hints: consumers must recheck actual resource readiness.
// No callbacks, device operations, allocation or scheduler reentry under lock.
// Kernel callers must exclude local interrupt reentry.
class WaitRegistry {
public:
    enum class Source : uint8_t { Tty=1, Socket, Storage, Timer, Ipc, Worker };
    enum class State : uint8_t { Empty, Armed, Blocked, Completing };
    struct Key {
        Source source{};
        uint32_t object=0;
        uint64_t generation=0;
    };
    struct Ticket {
        TaskHandle task{};
        uint64_t sequence=0;
    };
    struct Record {
        Ticket ticket{};
        Key key{};
        DispatchTicket dispatch{};
        WaitTicket wait{};
        uint32_t pid=0;
        uint32_t mask=0;
        uint32_t start=0;
        uint32_t duration=0;
        bool notified=false;
    };

    // Advisory snapshot only. Never grants completion or scheduling ownership.
    struct WakeSnapshot {
        uint32_t blocked=0;
        uint32_t notified=0;
        uint32_t transitional=0;
        bool has_deadline=false;
        uint32_t remaining_ticks=0;

        bool immediate() const noexcept {
            return notified || transitional || (has_deadline && !remaining_ticks);
        }
    };

    WakeSnapshot wake_snapshot(uint32_t now) noexcept {
        Sync::SpinGuard guard(lock_);
        WakeSnapshot result{};
        for (const auto& entry:entries_) {
            if (entry.state==State::Empty) continue;
            if (entry.state!=State::Blocked) {
                ++result.transitional;
                continue;
            }
            ++result.blocked;
            const auto& record=entry.record;
            // Timer hints cannot shorten the requested sleep duration.
            if (record.notified && record.key.source!=Source::Timer)
                ++result.notified;
            if (!record.duration) continue;
            const uint32_t elapsed=now-record.start;
            const uint32_t remaining=elapsed>=record.duration ? 0u : record.duration-elapsed;
            if (!result.has_deadline || remaining<result.remaining_ticks) {
                result.has_deadline=true;
                result.remaining_ticks=remaining;
            }
        }
        return result;
    }

    static constexpr bool same_key(Key a,Key b) noexcept {
        return a.source==b.source && a.object==b.object && a.generation==b.generation;
    }
    static constexpr bool expired(const Record& record,uint32_t now) noexcept {
        return record.duration && uint32_t(now-record.start)>=record.duration;
    }

    // Reserve before the final readiness check. An event delivered while
    // Armed is retained across scheduler Blocked publication.
    bool arm(uint32_t cpu,uint32_t pid,const DispatchTicket& dispatch,Key key,
             uint32_t mask,uint32_t start,uint32_t duration,Ticket& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (cpu>=CpuCapacity || cpu!=dispatch.cpu || !pid || !dispatch.generation ||
            !valid_task(dispatch.task) || !valid_key(key) || !mask || duration>0x7fffffffu) return false;
        auto& entry=entries_[dispatch.task.slot];
        if (entry.state!=State::Empty || entry.sequence==UINT64_MAX) return false;
        ++entry.sequence;
        entry.record={};
        entry.record.ticket={dispatch.task,entry.sequence};
        entry.record.dispatch=dispatch;
        entry.record.pid=pid;
        entry.record.key=key;
        entry.record.mask=mask;
        entry.record.start=start;
        entry.record.duration=duration;
        entry.state=State::Armed;
        result=entry.record.ticket;
        return true;
    }

    bool cancel_arm(uint32_t cpu,const Ticket& ticket) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (!entry || entry->state!=State::Armed || entry->record.dispatch.cpu!=cpu) return false;
        clear(*entry);
        return true;
    }

    // Called inside the scheduler stop commit after hardware restoration.
    // No resource readiness evaluation is performed here.
    bool commit_blocked(uint32_t cpu,const Ticket& ticket,const WaitTicket& wait) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (!entry || entry->state!=State::Armed || entry->record.dispatch.cpu!=cpu ||
            !wait.generation || !same_task(ticket.task,wait.task)) return false;
        entry->record.wait=wait;
        entry->state=State::Blocked;
        return true;
    }

    // Bounded notification suitable for an IRQ-excluded producer. Object
    // generations must never be reused while an old event can survive.
    uint32_t notify(Key key,uint32_t events) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!valid_key(key) || !events) return 0;
        uint32_t count=0;
        for (auto& entry:entries_) {
            if (entry.state!=State::Armed && entry.state!=State::Blocked) continue;
            if (!same_key(entry.record.key,key) || !(entry.record.mask&events)) continue;
            entry.record.notified=true;
            ++count;
        }
        return count;
    }

    // Take a snapshot without touching the process payload. The consumer
    // independently acquires a management lease and checks the real resource.
    bool inspect(uint32_t index,Record& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (index>=TaskCapacity || entries_[index].state!=State::Blocked) return false;
        result=entries_[index].record;
        return true;
    }

    // Consume only the observed hint BEFORE rechecking readiness, so an
    // intervening notification remains visible for the next evaluation.
    bool consume_hint(uint32_t caller,const Ticket& ticket) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (caller!=0 || !entry || entry->state!=State::Blocked) return false;
        entry->record.notified=false;
        return true;
    }

    // Exactly one completion claimant may attempt the scheduler wake.
    bool begin_completion(uint32_t caller,const Ticket& ticket,const WaitTicket& wait) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (caller!=0 || !entry || entry->state!=State::Blocked ||
            !wait.generation || !same_task(wait.task,ticket.task) ||
            entry->record.wait.generation!=wait.generation) return false;
        entry->state=State::Completing;
        return true;
    }

    // Successful wake retires the record; failed wake preserves it.
    bool finish_completion(uint32_t caller,const Ticket& ticket,bool published) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (caller!=0 || !entry || entry->state!=State::Completing) return false;
        if (published) clear(*entry);
        else {
            entry->record.notified=true;
            entry->state=State::Blocked;
        }
        return true;
    }

    // BSP may cancel only after independently proving terminal scheduler
    // state. A completion already in progress must first be resolved.
    bool cancel_terminal(uint32_t caller,TaskHandle task,bool terminal) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0 || !terminal || !valid_task(task)) return false;
        auto& entry=entries_[task.slot];
        if (entry.state==State::Empty) return true;
        if (!same_task(entry.record.ticket.task,task) || entry.state==State::Completing) return false;
        clear(entry);
        return true;
    }

    bool occupied(TaskHandle task) noexcept {
        Sync::SpinGuard guard(lock_);
        return valid_task(task) && entries_[task.slot].state!=State::Empty &&
            same_task(entries_[task.slot].record.ticket.task,task);
    }

private:
    struct Entry {
        uint64_t sequence=0;
        State state=State::Empty;
        Record record{};
    };
    static bool valid_task(TaskHandle task) noexcept {
        return task.slot<TaskCapacity && task.generation;
    }
    static bool valid_key(Key key) noexcept {
        const auto kind=static_cast<uint32_t>(key.source);
        return kind>=static_cast<uint32_t>(Source::Tty) &&
            kind<=static_cast<uint32_t>(Source::Worker) && key.object && key.generation;
    }
    Entry* find(const Ticket& ticket) noexcept {
        if (!valid_task(ticket.task) || !ticket.sequence) return nullptr;
        auto& entry=entries_[ticket.task.slot];
        return entry.state!=State::Empty && entry.sequence==ticket.sequence &&
            same_task(entry.record.ticket.task,ticket.task) ? &entry : nullptr;
    }
    static void clear(Entry& entry) noexcept {
        entry.record={};
        entry.state=State::Empty;
    }
    Sync::SpinLock lock_;
    Entry entries_[TaskCapacity]{};
};

}
#endif
