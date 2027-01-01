#ifndef YUANXIANGOS_PLATFORM_SMP_USER_MIGRATION_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_USER_MIGRATION_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error User migration is acceptance-only
#endif

#include "smp_user_fixture.h"
#include "../arch/x86/ap_user_context64.h"
#include "../process/smp_scheduler.h"

extern "C" const uint8_t ap_user_migration_program_start[];
extern "C" const uint8_t ap_user_migration_program_end[];
extern "C" const uint8_t ap_user_migration_resume[];
extern "C" const uint8_t ap_user_migration_terminal[];

namespace YuanxiangOS::Platform::SmpFixture::UserMigrationAcceptance {
namespace M = Memory;
namespace S = Process::Smp;
namespace R = X86::SchedulerReturn64;
namespace U = X86::ApUserReturn64;
namespace C = X86::ApUserContext64;
namespace H = UserAcceptance;
constexpr uintptr_t Code = H::Code;
constexpr uintptr_t Stack = H::Stack;
constexpr uintptr_t StackTop = H::StackTop;
constexpr uint32_t RoundsPerAp = 1000;
constexpr uint32_t PollLimit = 100000000u;
constexpr uint64_t Seed = 0x123456789abcdef0ULL;
constexpr uint64_t Multiplier = 6364136223846793005ULL;
constexpr uint64_t Increment = 1442695040888963407ULL;

struct Task {
    M::AddressSpace space{};
    M::Smp::AddressSpaceActivity activity;
    uintptr_t code_frame = 0;
    uintptr_t stack_frame = 0;
    X86::UserContext64 context{};
    S::DispatchTicket ticket{};
    uint64_t checksum = Seed;
    uint32_t progress = 0;
    bool terminal = false;
};
struct alignas(64) Cpu {
    uintptr_t return_rsp = 0;
    R::StackRange scheduler_range{};
    uint32_t dispatches = 0;
    uint32_t restored = 0;
    bool active = false;
};
inline Task task;
inline Cpu cpus[S::CpuCapacity];
inline S::Scheduler scheduler;
inline S::TaskHandle handle{};
inline Sync::AtomicU32 turn;
inline Sync::AtomicU32 occupants;
inline Sync::AtomicU32 done;
inline Sync::AtomicU32 failed;
inline uint32_t participants = 0;
inline uintptr_t directory = 0;
inline uintptr_t code_end = 0;
inline uintptr_t resume_rip = 0;
inline uintptr_t terminal_rip = 0;

inline uint32_t next_cpu(uint32_t id) noexcept {
    return id+1 == participants ? 1 : id+1;
}
inline uint32_t iterations() noexcept {
    return (participants-1u)*RoundsPerAp;
}
inline bool mapped() noexcept {
    const auto code=M::VirtualMemory::translate(task.space.directory,Code);
    const auto stack=M::VirtualMemory::translate(task.space.directory,Stack);
    return code.present && code.user && !code.writable && code.physical==task.code_frame &&
           stack.present && stack.user && stack.writable && stack.physical==task.stack_frame &&
           !M::VirtualMemory::translate(task.space.directory,Stack-M::PageSize).present;
}

// BSP only. A single persistent address space is shared by the migrating
// task, never by concurrently executing users. Keep existing per-AP tests.
inline bool prepare(const CpuRuntime::Table& table, uintptr_t root) noexcept {
    if (participants || !table.count() || table.count()>S::CpuCapacity ||
        M::VirtualMemory::active_directory()!=root || root!=M::VirtualMemory::kernel_directory()) return false;
    directory=root;
    participants=table.count();
    if (participants==1) { done.store_release(1); return true; }
    const uintptr_t start=reinterpret_cast<uintptr_t>(ap_user_migration_program_start);
    const uintptr_t end=reinterpret_cast<uintptr_t>(ap_user_migration_program_end);
    const uintptr_t resume=reinterpret_cast<uintptr_t>(ap_user_migration_resume);
    const uintptr_t terminal=reinterpret_cast<uintptr_t>(ap_user_migration_terminal);
    if (end<=start || end-start>M::PageSize || resume<=start || resume>=terminal || terminal>=end) return false;
    code_end=Code+(end-start);
    resume_rip=Code+(resume-start);
    terminal_rip=Code+(terminal-start);
    const auto before=M::PhysicalMemory::stats();
    task.code_frame=M::PhysicalMemory::allocate();
    task.stack_frame=M::PhysicalMemory::allocate();
    if (!task.code_frame || !task.stack_frame || task.code_frame==task.stack_frame ||
        !H::supervisor_range(root,task.code_frame,task.code_frame+M::PageSize) ||
        !H::supervisor_range(root,task.stack_frame,task.stack_frame+M::PageSize)) return false;
    auto* code=reinterpret_cast<uint8_t*>(task.code_frame);
    auto* stack=reinterpret_cast<uint8_t*>(task.stack_frame);
    for (uint32_t i=0;i<M::PageSize;++i) { code[i]=0xcc; stack[i]=0; }
    for (uintptr_t i=0;i<end-start;++i) code[i]=ap_user_migration_program_start[i];
    if (!M::VirtualMemory::create(task.space) ||
        !M::VirtualMemory::map(task.space,Code,task.code_frame,false) ||
        !M::VirtualMemory::map(task.space,Stack,task.stack_frame,true) || !mapped() ||
        !task.activity.initialize(task.space.directory)) return false;
    const auto after=M::PhysicalMemory::stats();
    if (before.free_pages<6 || after.free_pages!=before.free_pages-6 ||
        after.allocated_pages!=before.allocated_pages+6 || after.reserved_pages!=before.reserved_pages ||
        after.total_pages!=before.total_pages) return false;
    const uint32_t mask=(1u<<participants)-1u;
    if (!scheduler.initialize(mask) || !scheduler.create(1,mask & ~1u,handle)) return false;
    task.context.rip=Code;
    task.context.rsp=StackTop;
    task.context.rflags=2;
    task.context.rbx=Seed;
    task.context.rdi=iterations();
    task.context.rsi=Multiplier;
    task.context.rdx=Increment;
    if (!C::valid(task.context,Code,code_end,Stack,StackTop)) return false;
    turn.store_release(1);
    return true;
}

// Only the current owner can capture the persistent user context.
// The interrupt frame itself remains private to the current AP.
inline uintptr_t dispatch(uint32_t id, const X86::InterruptFrame64* frame) noexcept {
    if (!id || id>=participants) return 0;
    auto& cpu=cpus[id];
    if (!cpu.active || !H::owner_matches(H::cpus[id]) ||
        turn.load_acquire()!=id || occupants.load_acquire()!=1 ||
        task.ticket.cpu!=id || !S::same_task(task.ticket.task,handle) ||
        task.ticket.generation!=uint64_t(task.progress)+1 ||
        M::VirtualMemory::active_directory()!=task.space.directory ||
        !U::valid_trap_frame(H::trap_range(H::cpus[id]),reinterpret_cast<uintptr_t>(frame)) ||
        !U::valid_return_stack(cpu.scheduler_range,cpu.return_rsp)) return 0;
    X86::UserContext64 captured{};
    if (!C::capture(*frame,captured,Code,code_end,Stack,StackTop)) return 0;
    const bool terminal=task.progress==iterations();
    const uint64_t expected=terminal ? task.checksum : task.checksum*Multiplier+Increment;
    const uint64_t progress=terminal ? task.progress : task.progress+1u;
    if (captured.rip!=(terminal ? terminal_rip : resume_rip) ||
        captured.rsp!=(terminal ? StackTop : StackTop-24) ||
        captured.rbp!=(terminal ? 0 : StackTop-8) ||
        captured.rax!=progress || captured.rcx!=progress || captured.rbx!=expected ||
        captured.rdi!=iterations() || captured.rsi!=Multiplier || captured.rdx!=Increment ||
        captured.r8!=Seed || captured.r9!=Multiplier || captured.r10!=Increment ||
        captured.r11!=iterations() || captured.r12!=Seed || captured.r13!=Multiplier ||
        captured.r14!=Increment || captured.r15!=iterations()) return 0;
    if (!terminal && bool(captured.rflags & 0x40u)!=(progress==iterations())) return 0;
    const auto* stack=reinterpret_cast<const uint64_t*>(task.stack_frame+M::PageSize);
    if (stack[-1]!=0 || stack[-2]!=Seed || stack[-3]!=Increment) return 0;
    if (!scheduler.begin_stop(task.ticket,terminal ? S::StopAction::Terminal : S::StopAction::Ready) ||
        scheduler.migrate(handle,next_cpu(id))) return 0;
    task.context=captured;
    task.checksum=expected;
    task.progress=static_cast<uint32_t>(progress);
    task.terminal=terminal;
    cpu.active=false;
    return cpu.return_rsp;
}

inline bool execute(uint32_t id,R::StackRange scheduler_range,
                    CpuRuntime::PrivateResources& resource,const WorkGate& gate) noexcept {
    if (!id || id>=participants || !gate.permitted(id)) return false;
    auto& cpu=cpus[id];
    auto& local=H::cpus[id];
    const auto trap=H::trap_range(local);
    if (!local.restored || !H::owner_matches(local) ||
        resource.logical_id()!=id || resource.apic_id()!=local.apic_id ||
        !R::valid_stack(scheduler_range) || !R::disjoint(scheduler_range,trap)) return false;
    cpu.scheduler_range=scheduler_range;
    uint32_t idle=0;
    while (!done.load_acquire()) {
        if (failed.load_acquire() || !gate.permitted(id)) return false;
        if (turn.load_acquire()!=id) {
            if (++idle>=PollLimit) { failed.store_release(1); return false; }
            Sync::cpu_relax();
            continue;
        }
        idle=0;
        if (done.load_acquire()) break;
        S::DispatchTicket ticket{};
        if (!H::owner_matches(local) || M::VirtualMemory::active_directory()!=directory ||
            !C::valid(task.context,Code,code_end,Stack,StackTop) || !mapped() ||
            !scheduler.claim(id,ticket) || !S::same_task(ticket.task,handle) ||
            occupants.exchange_acq_rel(1)!=0) { failed.store_release(1); return false; }
        task.ticket=ticket;
        X86::DescriptorTablePointer64 old_idt{},active_idt{};
        asm volatile("sidt %0" : "=m"(old_idt));
        const auto old_rsp0=resource.descriptors().tss().rsp0;
        if (old_rsp0!=resource.kernel_stack_top() ||
            !task.activity.reserve_cpu(id) ||
            !resource.set_active_kernel_stack(old_rsp0,trap.top)) {
            failed.store_release(1); return false;
        }
        asm volatile("lidt %0" :: "m"(local.idt.pointer()) : "memory");
        uint64_t original_cr0=0;
        asm volatile("mov %%cr0, %0" : "=r"(original_cr0));
        const uint64_t restricted_cr0=original_cr0 | (1ULL<<3);
        asm volatile("mov %0, %%cr0" :: "r"(restricted_cr0) : "memory");
        bool ok=M::VirtualMemory::activate(task.space);
        uintptr_t original_rsp=0,returned_rsp=0;
        if (ok) {
            cpu.return_rsp=0;
            cpu.active=true;
            asm volatile("mov %%rsp, %0" : "=r"(original_rsp) :: "memory");
            ap_enter_user64(&task.context,&cpu.return_rsp);
            asm volatile("mov %%rsp, %0" : "=r"(returned_rsp) :: "memory");
            ok=!cpu.active && original_rsp==returned_rsp && H::owner_matches(local) &&
               M::VirtualMemory::active_directory()==task.space.directory &&
               U::valid_return_stack(scheduler_range,cpu.return_rsp);
        }
        // Restore the owning CPU completely before making the task ready.
        M::VirtualMemory::activate_kernel();
        asm volatile("mov %0, %%cr0" :: "r"(original_cr0) : "memory");
        asm volatile("lidt %0" :: "m"(old_idt) : "memory");
        const bool restored=resource.set_active_kernel_stack(trap.top,old_rsp0);
        asm volatile("sidt %0" : "=m"(active_idt));
        uint64_t observed_cr0=0;
        asm volatile("mov %%cr0, %0" : "=r"(observed_cr0));
        ok=ok && restored && H::owner_matches(local) && observed_cr0==original_cr0 &&
           active_idt.base==old_idt.base && active_idt.limit==old_idt.limit &&
           M::VirtualMemory::active_directory()==directory;
        for (uint32_t i=0;i<8;++i) if (local.trap_stack[i]!=H::Canary) ok=false;
        S::TaskSnapshot snapshot{};
        const uint32_t destination=next_cpu(id);
        ok=ok && scheduler.inspect(handle,snapshot) && snapshot.state==S::TaskState::Stopping &&
           snapshot.cpu==id && !scheduler.migrate(handle,destination);
        if (!ok || !task.activity.release_cpu(id)) { failed.store_release(1); return false; }
        M::Smp::AddressSpaceActivity::Snapshot activity{};
        if (!task.activity.snapshot(activity) || activity.active || activity.pending ||
            activity.invalidating || activity.retired) { failed.store_release(1); return false; }
        ++cpu.dispatches;
        ++cpu.restored;
        const bool terminal=task.terminal;
        cpu.return_rsp=0;
        task.ticket={};
        if (occupants.exchange_acq_rel(0)!=1) { failed.store_release(1); return false; }
        S::WaitTicket wait{};
        ok=scheduler.complete_stop(ticket,wait) && !scheduler.complete_stop(ticket,wait);
        if (ok && terminal) {
            ok=task.progress==iterations() && scheduler.inspect(handle,snapshot) &&
               snapshot.state==S::TaskState::Terminal && snapshot.cpu==S::NoCpu &&
               !scheduler.migrate(handle,destination);
        } else if (ok && destination!=id) ok=scheduler.migrate(handle,destination);
        if (!ok) { failed.store_release(1); return false; }
        // No shared task access on the source after publication.
        if (terminal) done.store_release(1);
        else turn.store_release(destination);
    }
    return !failed.load_acquire() && cpu.dispatches==RoundsPerAp+(id==1 ? 1u : 0u) &&
           cpu.restored==cpu.dispatches;
}

// BSP only, after the entire worker gate reports successful completion.
inline bool verify_and_reclaim(uint32_t count) noexcept {
    if (!count || count!=participants || failed.load_acquire() || !done.load_acquire() ||
        occupants.load_acquire() || M::VirtualMemory::active_directory()!=directory) return false;
    if (count==1) return !task.space.directory && !task.code_frame && !task.stack_frame;
    if (!task.terminal || task.progress!=iterations() || task.ticket.generation ||
        task.context.rip!=terminal_rip || task.context.rsp!=StackTop) return false;
    uint64_t expected=Seed;
    for (uint32_t i=0;i<iterations();++i) expected=expected*Multiplier+Increment;
    if (task.checksum!=expected || task.context.rbx!=expected) return false;
    for (uint32_t id=0;id<count;++id) {
        S::TaskHandle active{};
        const uint32_t dispatches=id ? RoundsPerAp+(id==1 ? 1u : 0u) : 0u;
        if (cpus[id].dispatches!=dispatches || cpus[id].restored!=dispatches ||
            cpus[id].active || cpus[id].return_rsp || scheduler.current(id,active) || scheduler.queued(id)) return false;
    }
    const auto* code=reinterpret_cast<const uint8_t*>(task.code_frame);
    for (uintptr_t i=0;i<code_end-Code;++i) if (code[i]!=ap_user_migration_program_start[i]) return false;
    S::TaskSnapshot snapshot{};
    if (!scheduler.inspect(handle,snapshot) || snapshot.state!=S::TaskState::Terminal ||
        snapshot.cpu!=S::NoCpu || snapshot.dispatch_generation!=uint64_t(iterations())+1 ||
        !task.activity.retire()) return false;
    const auto before=M::PhysicalMemory::stats();
    if (!M::VirtualMemory::destroy(task.space) || !M::PhysicalMemory::release(task.code_frame) ||
        !M::PhysicalMemory::release(task.stack_frame)) return false;
    task.code_frame=task.stack_frame=0;
    const auto after=M::PhysicalMemory::stats();
    return before.allocated_pages>=6 && after.free_pages==before.free_pages+6 &&
           after.allocated_pages==before.allocated_pages-6 && after.reserved_pages==before.reserved_pages &&
           after.total_pages==before.total_pages && scheduler.retire(handle) && !scheduler.inspect(handle,snapshot);
}

}
#endif
