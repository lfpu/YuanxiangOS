#ifndef YUANXIANGOS_PROCESS_SMP_SERVICE_REQUEST_H
#define YUANXIANGOS_PROCESS_SMP_SERVICE_REQUEST_H

#include "smp_scheduler.h"

namespace YuanxiangOS::Process::Smp {

// Fixed-capacity transport for explicitly authorized BSP service operations.
// This component grants no syscall authority and never accesses user memory.
// The caller validates execution ownership before reservation, and hardware
// departure plus the committed WaitTicket before publication. Local interrupt
// exclusion is required when used by the kernel. No external callback, device
// operation, allocation or wait may execute under the internal lock.
class ServiceRequests {
public:
    static constexpr uint32_t Capacity=TaskCapacity;
    static constexpr uint32_t MaxBytes=256;
    enum class Operation : uint8_t { LogWrite=1 };
    enum class State : uint8_t { Empty, Reserved, Pending, Serving, Completed };
    struct Ticket {
        TaskHandle task{};
        uint64_t sequence=0;
    };
    struct Request {
        Ticket ticket{};
        DispatchTicket dispatch{};
        WaitTicket wait{};
        uint32_t pid=0;
        uint32_t source=NoCpu;
        Operation operation=Operation::LogWrite;
        uint32_t bytes=0;
        uint8_t data[MaxBytes]{};
    };

    bool reserve(uint32_t cpu,uint32_t pid,const DispatchTicket& dispatch,
                 Operation operation,const uint8_t* data,uint32_t bytes,Ticket& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (!cpu || cpu>=CpuCapacity || cpu!=dispatch.cpu || !pid ||
            !dispatch.generation || !valid_task(dispatch.task) || !data ||
            operation!=Operation::LogWrite || !bytes || bytes>MaxBytes) return false;
        auto& entry=entries_[dispatch.task.slot];
        if (entry.state!=State::Empty || entry.sequence==UINT64_MAX) return false;
        ++entry.sequence;
        entry.request={};
        entry.request.ticket={dispatch.task,entry.sequence};
        entry.request.dispatch=dispatch;
        entry.request.pid=pid;
        entry.request.source=cpu;
        entry.request.operation=operation;
        entry.request.bytes=bytes;
        for (uint32_t i=0;i<bytes;++i) entry.request.data[i]=data[i];
        entry.state=State::Reserved;
        result=entry.request.ticket;
        return true;
    }

    bool publish(uint32_t cpu,const Ticket& ticket,const WaitTicket& wait,bool departed) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (!entry || entry->state!=State::Reserved || entry->request.source!=cpu ||
            !departed || !wait.generation || !same_task(ticket.task,wait.task)) return false;
        entry->request.wait=wait;
        entry->state=State::Pending;
        return true;
    }

    // Only an unpublished reservation may be abandoned by its AP owner.
    bool abort_reserved(uint32_t cpu,const Ticket& ticket) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (!entry || entry->state!=State::Reserved || entry->request.source!=cpu) return false;
        clear(*entry);
        return true;
    }

    // Return a value snapshot, never a pointer into shared queue storage.
    bool claim(uint32_t caller,Request& result) noexcept {
        Sync::SpinGuard guard(lock_);
        if (caller!=0) return false;
        for (uint32_t n=0;n<Capacity;++n) {
            const uint32_t index=(cursor_+n)%Capacity;
            auto& entry=entries_[index];
            if (entry.state!=State::Pending) continue;
            entry.state=State::Serving;
            result=entry.request;
            cursor_=(index+1)%Capacity;
            return true;
        }
        return false;
    }

    // Record the actual service result exactly once. A positive result
    // may represent a partial write but must not exceed the copied input.
    bool complete(uint32_t caller,const Ticket& ticket,int32_t result) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (caller!=0 || !entry || entry->state!=State::Serving ||
            result>static_cast<int32_t>(entry->request.bytes)) return false;
        entry->result=result;
        entry->state=State::Completed;
        return true;
    }

    bool completed(uint32_t caller,const Ticket& ticket,Request& request,int32_t& result) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (caller!=0 || !entry || entry->state!=State::Completed) return false;
        request=entry->request;
        result=entry->result;
        return true;
    }

    // The BSP must independently confirm wake publication or terminal
    // cancellation before allowing this request slot to be reused.
    bool retire(uint32_t caller,const Ticket& ticket,bool resolved) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (caller!=0 || !entry || entry->state!=State::Completed || !resolved) return false;
        clear(*entry);
        return true;
    }

    // Pending requests can be cancelled before any service side effect.
    // Serving requests cannot be silently cancelled or executed again.
    bool cancel_pending(uint32_t caller,const Ticket& ticket,bool terminal) noexcept {
        Sync::SpinGuard guard(lock_);
        auto* entry=find(ticket);
        if (caller!=0 || !entry || entry->state!=State::Pending || !terminal) return false;
        clear(*entry);
        return true;
    }

    bool occupied(TaskHandle task) noexcept {
        Sync::SpinGuard guard(lock_);
        return valid_task(task) && entries_[task.slot].state!=State::Empty &&
            same_task(entries_[task.slot].request.ticket.task,task);
    }

private:
    struct Entry {
        uint64_t sequence=0;
        State state=State::Empty;
        Request request{};
        int32_t result=0;
    };
    static bool valid_task(TaskHandle task) noexcept {
        return task.slot<Capacity && task.generation;
    }
    Entry* find(const Ticket& ticket) noexcept {
        if (!valid_task(ticket.task) || !ticket.sequence) return nullptr;
        auto& entry=entries_[ticket.task.slot];
        return entry.state!=State::Empty && entry.sequence==ticket.sequence &&
            same_task(entry.request.ticket.task,ticket.task) ? &entry : nullptr;
    }
    static void clear(Entry& entry) noexcept {
        entry.request={};
        entry.result=0;
        entry.state=State::Empty;
    }
    Sync::SpinLock lock_;
    Entry entries_[Capacity]{};
    uint32_t cursor_=0;
};

}
#endif
