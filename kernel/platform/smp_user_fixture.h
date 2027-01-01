#ifndef YUANXIANGOS_PLATFORM_SMP_USER_FIXTURE_H
#define YUANXIANGOS_PLATFORM_SMP_USER_FIXTURE_H

#if !defined(YUANXIANGOS_SMP_FIXTURE)
#error AP user execution is acceptance-only
#endif

#include "cpu_private_resources.h"
#include "cpu_local_access64.h"
#include "smp_work_gate.h"
#include "../arch/x86/ap_user_idt64.h"
#include "../arch/x86/ap_user_return64.h"
#include "../memory/physical_memory.h"
#include "../memory/virtual_memory.h"
#include "../memory/address_space_activity.h"
#include "../sync/atomic.h"

extern "C" void ap_enter_user64(const YuanxiangOS::X86::UserContext64*, uintptr_t*);
extern "C" void ap_user_vector6();
extern "C" void ap_user_vector7();
extern "C" void ap_user_vector13();
extern "C" void ap_user_vector14();
extern "C" void ap_user_vector128();
extern "C" void ap_terminal_exception64();

namespace YuanxiangOS::Platform::SmpFixture::UserAcceptance {
namespace M = Memory;
namespace R = X86::SchedulerReturn64;
namespace U = X86::ApUserReturn64;
constexpr uintptr_t Code = M::Paging64::UserStart;
constexpr uintptr_t Stack = Code + 2 * M::PageSize;
constexpr uintptr_t StackTop = Stack + M::PageSize;
constexpr uint32_t TrapBytes = 16384;
constexpr uint64_t Canary = 0x4752415048555345ULL;
constexpr uint64_t Token = 0x123456789abcdef0ULL;
constexpr uint32_t Cases = 7;

// Trusted bounded programs only. User code remains read-only; the stack
// is writable under the existing integer-only VMM policy, without NX claims.
inline constexpr uint8_t Program[] = {
    0x48,0x89,0xd8,0x50,0x59,0xcd,0x80,0x0f,0x0b,
    0xfa,0x0f,0x0b,
    0x0f,0x0b,
    0xdb,0xe3,0x0f,0x0b,
    0x48,0xa1,0x00,0x00,0x10,0x00,0x00,0x00,0x00,0x00,0x0f,0x0b,
    0xc6,0x07,0x90,0x0f,0x0b,
    0x48,0x8b,0x06,0x0f,0x0b
};
struct Expected {
    uint32_t entry;
    uint32_t rip;
    uint32_t vector;
    uint32_t error;
    uintptr_t fault_address;
};
inline constexpr Expected expectations[Cases] = {
    {0,7,128,0,0}, {9,9,13,0,0}, {12,12,6,0,0},
    {14,14,7,0,0}, {18,18,14,5,0x100000},
    {30,30,14,7,Code}, {35,35,14,4,Stack-8}
};
static_assert(sizeof(Program) == 40);
static_assert(Program[0] == 0x48 && Program[5] == 0xcd && Program[6] == 0x80);
static_assert(Program[9] == 0xfa && Program[12] == 0x0f && Program[13] == 0x0b);
static_assert(Program[14] == 0xdb && Program[15] == 0xe3);
static_assert(Program[18] == 0x48 && Program[19] == 0xa1);
static_assert(Program[30] == 0xc6 && Program[35] == 0x48);

struct alignas(4096) Cpu {
    uint64_t trap_stack[TrapBytes / 8]{};
    X86::ApUserIdt64 idt;
    M::AddressSpace space{};
    M::Smp::AddressSpaceActivity activity;
    uintptr_t code_frame = 0;
    uintptr_t stack_frame = 0;
    uintptr_t return_rsp = 0;
    R::StackRange scheduler_range{};
    X86::InterruptFrame64 observed{};
    uintptr_t fault_address = 0;
    uint32_t apic_id = 0;
    uint32_t test_case = 0;
    uint32_t traps = 0;
    bool active = false;
    bool restored = false;
};
inline Cpu cpus[CpuRuntime::MaxRuntimeCpus];
inline uint32_t participants = 0;
inline uintptr_t directory = 0;
inline M::PhysicalMemoryStats baseline{};
inline M::PhysicalMemoryStats prepared_stats{};
inline Sync::AtomicU32 completed;
inline Sync::AtomicU32 failed;

inline R::StackRange trap_range(const Cpu& cpu) noexcept {
    const auto bottom = reinterpret_cast<uintptr_t>(cpu.trap_stack);
    return {bottom,bottom+TrapBytes};
}
inline bool interrupts_disabled() noexcept {
    uint64_t flags;
    asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
    return !(flags & 0x200);
}
inline bool owner_matches(const Cpu& cpu) noexcept {
    const auto identity = CpuLocal::current_identity();
    return identity.valid && identity.id == cpu.apic_id && interrupts_disabled();
}
inline bool supervisor_range(uintptr_t root, uintptr_t bottom, uintptr_t top) noexcept {
    if (bottom >= top) return false;
    for (uintptr_t p = bottom & ~uintptr_t(4095); p < top; p += M::PageSize) {
        const auto map = M::VirtualMemory::translate(root,p);
        if (!map.present || map.user || !map.writable || map.physical != p) return false;
    }
    return true;
}
inline bool mapped(const Cpu& cpu) noexcept {
    const auto code = M::VirtualMemory::translate(cpu.space.directory,Code);
    const auto stack = M::VirtualMemory::translate(cpu.space.directory,Stack);
    const auto kernel = M::VirtualMemory::translate(cpu.space.directory,0x100000);
    return code.present && code.user && !code.writable && code.physical == cpu.code_frame &&
           stack.present && stack.user && stack.writable && stack.physical == cpu.stack_frame &&
           kernel.present && !kernel.user &&
           !M::VirtualMemory::translate(cpu.space.directory,Stack-M::PageSize).present;
}

// BSP only. Allocations remain retained on every incomplete preparation.
inline bool prepare(const CpuRuntime::Table& table, uintptr_t root) noexcept {
    if (participants || !table.count() || table.count() > CpuRuntime::MaxRuntimeCpus ||
        M::VirtualMemory::active_directory() != root || root != M::VirtualMemory::kernel_directory()) return false;
    baseline = M::PhysicalMemory::stats();
    directory = root;
    const uintptr_t handlers[] = {
        reinterpret_cast<uintptr_t>(&ap_terminal_exception64), reinterpret_cast<uintptr_t>(&ap_user_vector128),
        reinterpret_cast<uintptr_t>(&ap_user_vector6), reinterpret_cast<uintptr_t>(&ap_user_vector7),
        reinterpret_cast<uintptr_t>(&ap_user_vector13), reinterpret_cast<uintptr_t>(&ap_user_vector14),
        reinterpret_cast<uintptr_t>(&ap_enter_user64)
    };
    for (auto address : handlers)
        if (!M::VirtualMemory::supervisor_executable(root,address)) return false;
    for (uint32_t id=1; id<table.count(); ++id) {
        auto& cpu = cpus[id];
        const auto* entry = table.get(id);
        if (!entry || entry->logical_id != id) return false;
        cpu.apic_id = entry->apic_id;
        const auto range = trap_range(cpu);
        if (!supervisor_range(root,reinterpret_cast<uintptr_t>(&cpu),reinterpret_cast<uintptr_t>(&cpu)+sizeof(cpu)) ||
            !R::valid_stack(range)) return false;
        if (!cpu.idt.prepare(handlers[0],handlers[1],handlers[2],handlers[3],handlers[4],handlers[5])) return false;
        cpu.code_frame = M::PhysicalMemory::allocate();
        cpu.stack_frame = M::PhysicalMemory::allocate();
        if (!cpu.code_frame || !cpu.stack_frame || cpu.code_frame == cpu.stack_frame ||
            !M::Paging64::aligned(cpu.code_frame) || !M::Paging64::aligned(cpu.stack_frame) ||
            cpu.code_frame >= M::Paging64::PhysicalLimit || cpu.stack_frame >= M::Paging64::PhysicalLimit ||
            !supervisor_range(root,cpu.code_frame,cpu.code_frame+M::PageSize) ||
            !supervisor_range(root,cpu.stack_frame,cpu.stack_frame+M::PageSize)) return false;
        auto* code = reinterpret_cast<uint8_t*>(cpu.code_frame);
        auto* stack = reinterpret_cast<uint8_t*>(cpu.stack_frame);
        for (uint32_t i=0;i<M::PageSize;++i) { code[i]=0xcc; stack[i]=0; }
        for (uint32_t i=0;i<sizeof(Program);++i) code[i]=Program[i];
        for (uint32_t i=0;i<8;++i) cpu.trap_stack[i]=Canary;
        if (!M::VirtualMemory::create(cpu.space) ||
            !M::VirtualMemory::map(cpu.space,Code,cpu.code_frame,false) ||
            !M::VirtualMemory::map(cpu.space,Stack,cpu.stack_frame,true) || !mapped(cpu) ||
            !cpu.activity.initialize(cpu.space.directory)) return false;
    }
    prepared_stats=M::PhysicalMemory::stats();
    // Per AP: two data frames, one PML4 and three private lower-level tables.
    const uint32_t pages=(table.count()-1u)*6u;
    if (baseline.free_pages<pages || prepared_stats.free_pages!=baseline.free_pages-pages ||
        prepared_stats.allocated_pages!=baseline.allocated_pages+pages ||
        prepared_stats.total_pages!=baseline.total_pages ||
        prepared_stats.reserved_pages!=baseline.reserved_pages) return false;
    participants=table.count();
    return true;
}

// Trap dispatch runs only on the actual owning AP's private RSP0 stack.
// A malformed or unexpected frame never supplies a kernel return pointer.
inline uintptr_t dispatch(const X86::InterruptFrame64* frame) noexcept {
    const auto identity = CpuLocal::current_identity();
    if (!identity.valid || !interrupts_disabled()) return 0;
    for (uint32_t id=1;id<participants;++id) {
        auto& cpu=cpus[id];
        if (cpu.apic_id != identity.id) continue;
        if (!cpu.active || cpu.test_case >= Cases ||
            M::VirtualMemory::active_directory()!=cpu.space.directory ||
            !U::valid_trap_frame(trap_range(cpu),reinterpret_cast<uintptr_t>(frame)) ||
            !U::valid_return_stack(cpu.scheduler_range,cpu.return_rsp) ||
            !U::valid_user_frame(*frame,Code,Code+sizeof(Program),Stack,StackTop) ||
            !U::valid_error(frame->int_no,frame->err_code)) break;
        cpu.observed=*frame;
        cpu.fault_address=0;
        if (frame->int_no==14) asm volatile("mov %%cr2, %0" : "=r"(cpu.fault_address));
        cpu.active=false;
        ++cpu.traps;
        return cpu.return_rsp;
    }
    failed.store_release(1);
    return 0;
}

inline bool execute(uint32_t id, R::StackRange scheduler_range,
                    CpuRuntime::PrivateResources& resource, const WorkGate& gate) noexcept {
    if (!id || id>=participants || !gate.permitted(id)) return false;
    auto& cpu=cpus[id];
    const auto range=trap_range(cpu);
    if (!owner_matches(cpu) || resource.logical_id()!=id || resource.apic_id()!=cpu.apic_id ||
        !R::valid_stack(scheduler_range) || !R::disjoint(scheduler_range,range) ||
        M::VirtualMemory::active_directory()!=directory || !mapped(cpu)) return false;
    X86::DescriptorTablePointer64 old_idt{}, active_idt{};
    asm volatile("sidt %0" : "=m"(old_idt));
    const auto old_rsp0=resource.descriptors().tss().rsp0;
    if (old_rsp0!=resource.kernel_stack_top()) return false;
    if (!cpu.activity.reserve_cpu(id)) return false;
    if (!resource.set_active_kernel_stack(old_rsp0,range.top)) return false;
    cpu.scheduler_range=scheduler_range;
    asm volatile("lidt %0" :: "m"(cpu.idt.pointer()) : "memory");
    uint64_t original_cr0=0;
    asm volatile("mov %%cr0, %0" : "=r"(original_cr0));
    const uint64_t restricted_cr0=original_cr0 | (1ULL<<3);
    asm volatile("mov %0, %%cr0" :: "r"(restricted_cr0) : "memory");
    bool ok=M::VirtualMemory::activate(cpu.space);
    for (uint32_t n=0;ok && n<Cases;++n) {
        if (!gate.permitted(id) || failed.load_acquire()) { ok=false; break; }
        const auto& expected=expectations[n];
        X86::UserContext64 context{};
        context.rip=Code+expected.entry;
        context.rsp=StackTop;
        context.rflags=2;
        context.rbx=Token ^ id;
        context.rdi=Code;
        context.rsi=Stack-8;
        cpu.test_case=n;
        cpu.return_rsp=0;
        cpu.active=true;
        ap_enter_user64(&context,&cpu.return_rsp);
        const auto& f=cpu.observed;
        ok=!cpu.active && cpu.traps==n+1 && owner_matches(cpu) &&
           M::VirtualMemory::active_directory()==cpu.space.directory &&
           f.int_no==expected.vector && f.err_code==expected.error &&
           f.rip==Code+expected.rip && f.rsp==StackTop && cpu.fault_address==expected.fault_address &&
           f.rbx==(Token ^ id);
        if (!n) ok=ok && f.rax==(Token ^ id) && f.rcx==(Token ^ id) &&
            *reinterpret_cast<const uint64_t*>(cpu.stack_frame+M::PageSize-8)==(Token ^ id);
        cpu.return_rsp=0;
        for (uint32_t i=0;i<8;++i) if (cpu.trap_stack[i]!=Canary) ok=false;
    }
    M::VirtualMemory::activate_kernel();
    asm volatile("mov %0, %%cr0" :: "r"(original_cr0) : "memory");
    asm volatile("lidt %0" :: "m"(old_idt) : "memory");
    const bool stack_restored=resource.set_active_kernel_stack(range.top,old_rsp0);
    asm volatile("sidt %0" : "=m"(active_idt));
    uint64_t observed_cr0=0;
    asm volatile("mov %%cr0, %0" : "=r"(observed_cr0));
    ok=ok && stack_restored && owner_matches(cpu) && observed_cr0==original_cr0 &&
       active_idt.base==old_idt.base && active_idt.limit==old_idt.limit &&
       M::VirtualMemory::active_directory()==directory && !cpu.active && !cpu.return_rsp;
    if (!ok || !cpu.activity.release_cpu(id)) { failed.store_release(1); return false; }
    cpu.restored=true;
    completed.fetch_or_acq_rel(1u<<id);
    return true;
}

// BSP only, after the worker gate proves every AP has returned to Ring0.
inline bool verify_and_reclaim(uint32_t count) noexcept {
    if (!count || count!=participants || failed.load_acquire() ||
        completed.load_acquire()!=((1u<<count)-2u) ||
        M::VirtualMemory::active_directory()!=directory) return false;
    for (uint32_t id=1;id<count;++id) {
        auto& cpu=cpus[id];
        if (!cpu.restored || cpu.active || cpu.return_rsp || cpu.traps!=Cases || !cpu.activity.retire()) return false;
        const auto* code=reinterpret_cast<const uint8_t*>(cpu.code_frame);
        for (uint32_t i=0;i<sizeof(Program);++i) if (code[i]!=Program[i]) return false;
    }
    // Other fixtures and AP startup may allocate permanent resources
    // between prepare and reclaim. Measure only this fixture's release.
    const auto before=M::PhysicalMemory::stats();
    for (uint32_t id=1;id<count;++id) {
        auto& cpu=cpus[id];
        if (!M::VirtualMemory::destroy(cpu.space) || !M::PhysicalMemory::release(cpu.code_frame) ||
            !M::PhysicalMemory::release(cpu.stack_frame)) return false;
        cpu.code_frame=cpu.stack_frame=0;
    }
    const auto after=M::PhysicalMemory::stats();
    const uint32_t pages=(count-1u)*6u;
    return before.allocated_pages>=pages && after.free_pages==before.free_pages+pages &&
           after.allocated_pages==before.allocated_pages-pages &&
           after.reserved_pages==before.reserved_pages && after.total_pages==before.total_pages;
}

}
#endif
