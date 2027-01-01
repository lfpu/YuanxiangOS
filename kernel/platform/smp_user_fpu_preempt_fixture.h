#ifndef YUANXIANGOS_PLATFORM_SMP_USER_FPU_PREEMPT_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_USER_FPU_PREEMPT_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error AP user preemption is acceptance-only
#endif

#include "smp_user_fixture.h"
#include "smp_fpu_fixture.h"
#include "../arch/x86/ap_fpu_preempt_state64.h"
#include "smp_local_timer.h"
#include "apic_probe.h"
#include "../arch/x86/ap_preempt_context64.h"
#include "../arch/x86/ap_preempt_idt64.h"
#include "../process/smp_scheduler.h"

extern "C" void ap_enter_preemptible_user64(const YuanxiangOS::X86::UserContext64*,uintptr_t*);
extern "C" void ap_user_vector226();
extern "C" void ap_runtime_spurious_entry64();
extern "C" const uint8_t ap_fpu_preempt_program_start[];
extern "C" const uint8_t ap_fpu_preempt_program_end[];
extern "C" const uint8_t ap_fpu_preempt_program_after_inc[];
extern "C" const uint8_t ap_fpu_preempt_program_after_xor[];
extern "C" const uint8_t ap_fpu_preempt_program_after_mov[];

namespace YuanxiangOS::Platform::SmpFixture::UserFpuPreemptAcceptance {
namespace F=X86::FpuContext64;
namespace B=FpuAcceptance;
namespace M=Memory;
namespace S=Process::Smp;
namespace H=UserAcceptance;
namespace C=X86::ApPreemptContext64;
namespace R=X86::SchedulerReturn64;
namespace U=X86::ApUserReturn64;
constexpr uintptr_t Code=H::Code;
constexpr uintptr_t Stack=H::Stack;
constexpr uintptr_t StackTop=H::StackTop;
constexpr uint32_t Rounds=32;
constexpr uint32_t PollLimit=100000000u;
constexpr uint64_t Seed=0x4752415048465055ULL;
constexpr uint32_t TrustedMask=F::FallbackMxcsrMask;

struct alignas(64) Cpu {
    X86::ApPreemptIdt64 idt;
    LocalTimer timer;
    F::Image original;
    F::Image observed;
    uint32_t mask=0;
    uint32_t fpu_restored=0;
    uintptr_t return_rsp=0;
    R::StackRange scheduler_range{};
    uint32_t dispatches=0;
    bool active=false;
};
struct Task {
    M::AddressSpace space{};
    M::Smp::AddressSpaceActivity activity;
    uintptr_t code_frame=0;
    uintptr_t stack_frame=0;
    X86::UserContext64 context{};
    F::Image initial;
    F::Image floating_point;
    F::Image expected;
    uint32_t arithmetic_samples=0;
    S::DispatchTicket ticket{};
    uint32_t preemptions=0;
    uint32_t progress_samples=0;
    bool terminal=false;
};
inline Cpu cpus[S::CpuCapacity];
inline Task task;
inline S::Scheduler scheduler;
inline S::TaskHandle handle{};
inline Sync::AtomicU32 turn;
inline Sync::AtomicU32 occupants;
inline Sync::AtomicU32 failed;
inline Sync::AtomicU32 done;
inline uint32_t participants=0;
inline uintptr_t directory=0;
inline uintptr_t local_base=0;
inline uintptr_t code_end=0;
inline uintptr_t after_inc=0;
inline uintptr_t after_xor=0;
inline uintptr_t after_mov=0;
inline uint32_t iterations() noexcept { return (participants-1u)*Rounds; }
inline uint32_t next_cpu(uint32_t id) noexcept { return id+1==participants ? 1 : id+1; }

inline bool mapped() noexcept {
    const auto code=M::VirtualMemory::translate(task.space.directory,Code);
    const auto stack=M::VirtualMemory::translate(task.space.directory,Stack);
    return code.present && code.user && !code.writable && code.physical==task.code_frame &&
           stack.present && stack.user && stack.writable && stack.physical==task.stack_frame &&
           !M::VirtualMemory::translate(task.space.directory,Stack-M::PageSize).present;
}

// BSP only. Preparation never starts a timer or enables an AP interrupt.
inline bool prepare(const CpuRuntime::Table& table,uintptr_t root) noexcept {
    if (participants || !table.count() || table.count()>S::CpuCapacity ||
        M::VirtualMemory::active_directory()!=root || root!=M::VirtualMemory::kernel_directory()) return false;
    participants=table.count();
    directory=root;
    if (participants==1) { done.store_release(1); return true; }
    const auto* local=ApicProbe::local();
    if (!local || !local->hardware_enabled) return false;
    local_base=static_cast<uintptr_t>(local->physical_address);
    const auto mmio=M::VirtualMemory::translate(root,local_base);
    if (!M::VirtualMemory::mmio_mapping(local_base) || !mmio.present || mmio.user ||
        !mmio.writable || mmio.physical!=local_base || !LocalApic(local_base).valid(local->id)) return false;
    const uintptr_t terminal=reinterpret_cast<uintptr_t>(&ap_terminal_exception64);
    const uintptr_t timer=reinterpret_cast<uintptr_t>(&ap_user_vector226);
    const uintptr_t spurious=reinterpret_cast<uintptr_t>(&ap_runtime_spurious_entry64);
    if (!M::VirtualMemory::supervisor_executable(root,terminal) ||
        !M::VirtualMemory::supervisor_executable(root,timer) ||
        !M::VirtualMemory::supervisor_executable(root,spurious) ||
        !M::VirtualMemory::supervisor_executable(root,reinterpret_cast<uintptr_t>(&ap_enter_preemptible_user64))) return false;
    for (uint32_t id=1;id<participants;++id) {
        auto& cpu=cpus[id];
        const auto address=reinterpret_cast<uintptr_t>(&cpu);
        if (!H::supervisor_range(root,address,address+sizeof(cpu)) ||
            !cpu.idt.prepare(terminal,timer,spurious)) return false;
    }
    const uintptr_t start=reinterpret_cast<uintptr_t>(ap_fpu_preempt_program_start);
    const uintptr_t end=reinterpret_cast<uintptr_t>(ap_fpu_preempt_program_end);
    const uintptr_t inc=reinterpret_cast<uintptr_t>(ap_fpu_preempt_program_after_inc);
    const uintptr_t xor_end=reinterpret_cast<uintptr_t>(ap_fpu_preempt_program_after_xor);
    const uintptr_t mov_end=reinterpret_cast<uintptr_t>(ap_fpu_preempt_program_after_mov);
    if (end<=start || end-start!=13 || inc-start!=3 || xor_end-start!=8 || mov_end-start!=11) return false;
    code_end=Code+end-start;
    after_inc=Code+inc-start;
    after_xor=Code+xor_end-start;
    after_mov=Code+mov_end-start;
    if (!H::supervisor_range(root,reinterpret_cast<uintptr_t>(&task),reinterpret_cast<uintptr_t>(&task)+sizeof(task)) ||
        !F::initialize(task.initial,TrustedMask)) return false;
    B::pattern(task.initial,0,173);
    task.initial.bytes[1]=0x07;
    F::write32(task.initial,24,F::DefaultMxcsr|0x2000);
    task.floating_point=task.initial;
    const auto before=M::PhysicalMemory::stats();
    task.code_frame=M::PhysicalMemory::allocate();
    task.stack_frame=M::PhysicalMemory::allocate();
    if (!task.code_frame || !task.stack_frame || task.code_frame==task.stack_frame ||
        !H::supervisor_range(root,task.code_frame,task.code_frame+M::PageSize) ||
        !H::supervisor_range(root,task.stack_frame,task.stack_frame+M::PageSize)) return false;
    auto* code=reinterpret_cast<uint8_t*>(task.code_frame);
    auto* stack=reinterpret_cast<uint64_t*>(task.stack_frame);
    for (uint32_t i=0;i<M::PageSize;++i) code[i]=0xcc;
    for (uintptr_t i=0;i<end-start;++i) code[i]=ap_fpu_preempt_program_start[i];
    for (uint32_t i=0;i<M::PageSize/8;++i) stack[i]=Seed^i;
    if (!M::VirtualMemory::create(task.space) ||
        !M::VirtualMemory::map(task.space,Code,task.code_frame,false) ||
        !M::VirtualMemory::map(task.space,Stack,task.stack_frame,true) || !mapped() ||
        !task.activity.initialize(task.space.directory)) return false;
    const auto after=M::PhysicalMemory::stats();
    if (before.free_pages<6 || after.free_pages!=before.free_pages-6 ||
        after.allocated_pages!=before.allocated_pages+6 || after.total_pages!=before.total_pages ||
        after.reserved_pages!=before.reserved_pages) return false;
    const uint32_t mask=(1u<<participants)-1u;
    if (!scheduler.initialize(mask) || !scheduler.create(1,mask&~1u,handle)) return false;
    task.context={Seed^15,Seed^14,Seed^13,Seed^12,Seed^11,Seed^10,Seed^9,Seed^8,
                  Seed^7,Seed^6,Seed^5,0,Seed^3,Seed^2,0,Code,StackTop-32,0x202};
    if (!C::valid(task.context,Code,code_end,Stack,StackTop)) return false;
    turn.store_release(1);
    return true;
}

// Actual timer delivery, not a software yield, captures the user context.
inline uintptr_t dispatch(uint32_t id,const X86::InterruptFrame64* frame) noexcept {
    if (!id || id>=participants) return 0;
    auto& cpu=cpus[id];
    if (!cpu.active || !H::owner_matches(H::cpus[id]) ||
        turn.load_acquire()!=id || occupants.load_acquire()!=1 ||
        task.ticket.cpu!=id || !S::same_task(task.ticket.task,handle) ||
        task.ticket.generation!=uint64_t(task.preemptions)+1 ||
        M::VirtualMemory::active_directory()!=task.space.directory ||
        !U::valid_trap_frame(H::trap_range(H::cpus[id]),reinterpret_cast<uintptr_t>(frame)) ||
        !U::valid_return_stack(cpu.scheduler_range,cpu.return_rsp)) return 0;
    X86::UserContext64 captured{};
    if (!C::capture(*frame,captured,Code,code_end,Stack,StackTop)) return 0;
    if (captured.rip!=Code && captured.rip!=after_inc && captured.rip!=after_xor && captured.rip!=after_mov) return 0;
    const bool before_xor=captured.rip==after_inc;
    const bool before_mov=before_xor || captured.rip==after_xor;
    if (before_mov && !captured.rax) return 0;
    if (captured.rbx!=(before_mov ? captured.rax-1 : captured.rax) ||
        captured.rax<task.context.rax || captured.rsp!=StackTop-32 ||
        captured.r15!=(Seed^15) || captured.r14!=(Seed^14) || captured.r13!=(Seed^13) ||
        captured.r12!=(Seed^12) || captured.r11!=(Seed^11) || captured.r10!=(Seed^10) ||
        captured.r9!=(Seed^9) || captured.r8!=(Seed^8) || captured.rdi!=(Seed^7) ||
        captured.rsi!=(Seed^6) || captured.rbp!=(Seed^5) || captured.rdx!=(Seed^3) ||
        captured.rcx!=(Seed^2)) return 0;
    // All interrupt consumers use -mgeneral-regs-only. No compiler
    // generated SIMD may execute before capturing the live user image.
    F::save(task.floating_point);
    if (!F::valid_image(task.floating_point,cpu.mask) ||
        !X86::ApFpuPreemptState64::expected(task.initial,captured.rax,before_xor,TrustedMask,task.expected) ||
        !B::compare(task.floating_point,task.expected)) return 0;
    const uint64_t arithmetic=captured.rax-(before_xor ? 1u : 0u);
    const bool previous_before_xor=task.context.rip==after_inc;
    const uint64_t previous=task.context.rax-(previous_before_xor ? 1u : 0u);
    if (arithmetic<previous) return 0;
    if (arithmetic>previous) ++task.arithmetic_samples;
    if (!cpu.timer.acknowledge()) return 0;
    if (captured.rax>task.context.rax) ++task.progress_samples;
    const bool terminal=task.preemptions+1==iterations();
    if (!scheduler.begin_stop(task.ticket,terminal ? S::StopAction::Terminal : S::StopAction::Ready) ||
        scheduler.migrate(handle,next_cpu(id))) return 0;
    task.context=captured;
    ++task.preemptions;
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
        !R::valid_stack(scheduler_range) || !R::disjoint(scheduler_range,trap) ||
        M::VirtualMemory::active_directory()!=directory) return false;
    // Establish the restricted AP interrupt baseline. The later runtime
    // IPI receiver independently verifies this same masked baseline.
    if (!LocalApic(local_base).prepare_receiver(local.apic_id) ||
        !cpu.timer.acquire(local_base,local.apic_id)) return false;
    if (!B::cpus[id].restored || !F::valid_mask(B::cpus[id].mask) ||
        (B::cpus[id].mask&TrustedMask)!=TrustedMask) return false;
    cpu.mask=B::cpus[id].mask;
    cpu.scheduler_range=scheduler_range;
    uint32_t idle=0;
    while (!done.load_acquire()) {
        if (failed.load_acquire() || !gate.permitted(id)) {
            cpu.timer.mask_after_failure(); return false;
        }
        if (turn.load_acquire()!=id) {
            if (++idle>=PollLimit) {
                failed.store_release(1); cpu.timer.mask_after_failure(); return false;
            }
            Sync::cpu_relax();
            continue;
        }
        idle=0;
        if (done.load_acquire()) break;
        S::DispatchTicket ticket{};
        if (!H::owner_matches(local) || M::VirtualMemory::active_directory()!=directory ||
            !C::valid(task.context,Code,code_end,Stack,StackTop) || !mapped() ||
            !scheduler.claim(id,ticket) || !S::same_task(ticket.task,handle) ||
            occupants.exchange_acq_rel(1)!=0) {
            failed.store_release(1); return false;
        }
        task.ticket=ticket;
        X86::DescriptorTablePointer64 old_idt{},active_idt{};
        asm volatile("sidt %0" : "=m"(old_idt));
        const auto old_rsp0=resource.descriptors().tss().rsp0;
        if (old_rsp0!=resource.kernel_stack_top() || !task.activity.reserve_cpu(id) ||
            !resource.set_active_kernel_stack(old_rsp0,trap.top)) {
            failed.store_release(1); return false;
        }
        asm volatile("lidt %0" :: "m"(cpu.idt.pointer()) : "memory");
        const uint64_t original_cr0=B::read_cr0();
        const uint64_t original_cr4=B::read_cr4();
        if (!F::supported_control_state(original_cr4) || !F::valid_image(task.floating_point,cpu.mask)) {
            failed.store_release(1); return false;
        }
        const uint64_t enabled0=F::enabled_cr0(original_cr0);
        const uint64_t enabled4=F::enabled_cr4(original_cr4);
        B::write_cr0(enabled0);
        B::write_cr4(enabled4);
        if (B::read_cr0()!=enabled0 || B::read_cr4()!=enabled4) {
            failed.store_release(1); return false;
        }
        F::save(cpu.original);
        if (!F::valid_image(cpu.original,cpu.mask) || !F::restore(task.floating_point,cpu.mask)) {
            failed.store_release(1); return false;
        }
        bool ok=M::VirtualMemory::activate(task.space);
        uintptr_t original_rsp=0,returned_rsp=0;
        if (ok) {
            cpu.return_rsp=0;
            cpu.active=true;
            asm volatile("mov %%rsp, %0" : "=r"(original_rsp) :: "memory");
            ok=cpu.timer.arm();
            if (ok) ap_enter_preemptible_user64(&task.context,&cpu.return_rsp);
            asm volatile("mov %%rsp, %0" : "=r"(returned_rsp) :: "memory");
            ok=ok && !cpu.active && original_rsp==returned_rsp && H::owner_matches(local) &&
               M::VirtualMemory::active_directory()==task.space.directory &&
               U::valid_return_stack(scheduler_range,cpu.return_rsp) &&
               !cpu.timer.armed() && cpu.timer.deliveries()==cpu.dispatches+1;
        }
        // Restore the CPU's original floating-point environment before
        // restoring CR0/CR4 or publishing any task ownership transition.
        const bool original_restored=F::restore(cpu.original,cpu.mask);
        if (original_restored) F::save(cpu.observed);
        const bool fpu_restored=original_restored && B::compare(cpu.observed,cpu.original);
        B::write_cr4(original_cr4);
        B::write_cr0(original_cr0);
        ok=ok && fpu_restored && B::read_cr4()==original_cr4 && B::read_cr0()==original_cr0;
        if (ok) ++cpu.fpu_restored;
        // Never release ownership when an interrupt remains unconfirmed.
        if (!ok) {
            cpu.timer.mask_after_failure();
            failed.store_release(1);
            return false;
        }
        M::VirtualMemory::activate_kernel();
        asm volatile("mov %0, %%cr0" :: "r"(original_cr0) : "memory");
        asm volatile("lidt %0" :: "m"(old_idt) : "memory");
        const bool restored=resource.set_active_kernel_stack(trap.top,old_rsp0);
        asm volatile("sidt %0" : "=m"(active_idt));
        uint64_t observed_cr0=0;
        asm volatile("mov %%cr0, %0" : "=r"(observed_cr0));
        ok=restored && H::owner_matches(local) && observed_cr0==original_cr0 &&
           B::read_cr4()==original_cr4 &&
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
        const bool terminal=task.terminal;
        cpu.return_rsp=0;
        task.ticket={};
        if (occupants.exchange_acq_rel(0)!=1) { failed.store_release(1); return false; }
        S::WaitTicket wait{};
        ok=scheduler.complete_stop(ticket,wait) && !scheduler.complete_stop(ticket,wait);
        if (ok && terminal) {
            ok=task.preemptions==iterations() && scheduler.inspect(handle,snapshot) &&
               snapshot.state==S::TaskState::Terminal && snapshot.cpu==S::NoCpu &&
               !scheduler.migrate(handle,destination);
        } else if (ok && destination!=id) ok=scheduler.migrate(handle,destination);
        if (!ok) { failed.store_release(1); return false; }
        if (terminal) done.store_release(1);
        else turn.store_release(destination);
    }
    // Each AP restores its own timer before reporting worker completion.
    const bool released=cpu.timer.release();
    return released && !failed.load_acquire() && cpu.dispatches==Rounds &&
           cpu.fpu_restored==cpu.dispatches &&
           cpu.timer.deliveries()==Rounds && !cpu.timer.acquired() && !cpu.timer.armed();
}

inline bool verify_and_reclaim(uint32_t count) noexcept {
    if (!count || count!=participants || failed.load_acquire() || !done.load_acquire() ||
        occupants.load_acquire() || M::VirtualMemory::active_directory()!=directory) return false;
    if (count==1) return !task.space.directory && !task.code_frame && !task.stack_frame;
    if (!task.terminal || task.preemptions!=iterations() || task.ticket.generation ||
        !task.progress_samples || !task.arithmetic_samples || !task.context.rax ||
        !B::compare(task.floating_point,task.expected) ||
        !C::valid(task.context,Code,code_end,Stack,StackTop)) return false;
    for (uint32_t id=0;id<count;++id) {
        const auto& cpu=cpus[id];
        S::TaskHandle active{};
        if (cpu.dispatches!=(id ? Rounds : 0u) ||
            cpu.fpu_restored!=cpu.dispatches ||
            cpu.timer.deliveries()!=cpu.dispatches || cpu.timer.acquired() || cpu.timer.armed() ||
            cpu.active || cpu.return_rsp || scheduler.current(id,active) || scheduler.queued(id)) return false;
    }
    const auto* stack=reinterpret_cast<const uint64_t*>(task.stack_frame);
    for (uint32_t i=0;i<M::PageSize/8;++i) if (stack[i]!=(Seed^i)) return false;
    const auto* code=reinterpret_cast<const uint8_t*>(task.code_frame);
    for (uintptr_t i=0;i<code_end-Code;++i) if (code[i]!=ap_fpu_preempt_program_start[i]) return false;
    S::TaskSnapshot snapshot{};
    if (!scheduler.inspect(handle,snapshot) || snapshot.state!=S::TaskState::Terminal ||
        snapshot.cpu!=S::NoCpu || snapshot.dispatch_generation!=iterations() || !task.activity.retire()) return false;
    const auto before=M::PhysicalMemory::stats();
    if (!M::VirtualMemory::destroy(task.space) || !M::PhysicalMemory::release(task.code_frame) ||
        !M::PhysicalMemory::release(task.stack_frame)) return false;
    task.code_frame=task.stack_frame=0;
    const auto after=M::PhysicalMemory::stats();
    return before.allocated_pages>=6 && after.free_pages==before.free_pages+6 &&
           after.allocated_pages==before.allocated_pages-6 && after.total_pages==before.total_pages &&
           after.reserved_pages==before.reserved_pages && scheduler.retire(handle) && !scheduler.inspect(handle,snapshot);
}

}
#endif
