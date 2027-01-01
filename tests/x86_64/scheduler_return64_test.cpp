#include "../../kernel/arch/x86/scheduler_return64.h"
#include <cassert>
#include <cstdio>
#include <thread>

using namespace YuanxiangOS::X86::SchedulerReturn64;
using namespace YuanxiangOS::Process::Smp;

static void stack_validation() {
    constexpr StackRange stack{0x200000, 0x204000};
    assert(valid_stack(stack));
    assert(!valid_stack({0, 0x4000}));
    assert(!valid_stack({0x200001, 0x204000}));
    assert(!valid_stack({0x200000, 0x204001}));
    assert(!valid_stack({0x200000, 0x200800}));
    assert(!valid_stack({0x204000, 0x200000}));
    assert(!valid_stack({0xFFFFF000ULL, 0x100001000ULL}));
    assert(disjoint(stack, {0x204000, 0x208000}));
    assert(!disjoint(stack, {0x203000, 0x207000}));
    assert(valid_return_frame(stack, 0x203FC8));
    assert(valid_return_frame(stack, stack.bottom + 8));
    assert(!valid_return_frame(stack, 0x203FD8));
    assert(!valid_return_frame(stack, 0x203FC0));
    assert(!valid_return_frame(stack, stack.bottom - 16));
    std::puts("[PASS] Stack ranges, alignment, overlap and return-frame bounds");
}

static void return_lifecycle() {
    Context context;
    constexpr StackRange scheduler_stack{0x200000, 0x204000};
    constexpr StackRange task_stack{0x300000, 0x304000};
    constexpr DispatchTicket ticket{{1, 2}, 0, 3};
    constexpr uintptr_t directory = 0x400000;
    constexpr uintptr_t saved_rsp = 0x203FC8;
    uintptr_t destination = 0;
    assert(!context.arm(0, ticket, directory, task_stack, saved_rsp, true));
    assert(!context.prepare(CpuCapacity, scheduler_stack));
    assert(context.prepare(0, scheduler_stack));
    assert(!context.prepare(0, scheduler_stack));
    assert(!context.arm(1, ticket, directory, task_stack, saved_rsp, true));
    assert(!context.arm(0, ticket, directory, task_stack, saved_rsp, false));
    assert(!context.arm(0, ticket, directory + 1, task_stack, saved_rsp, true));
    assert(!context.arm(0, ticket, directory, scheduler_stack, saved_rsp, true));
    assert(!context.arm(0, ticket, directory, task_stack, saved_rsp + 8, true));
    assert(context.arm(0, ticket, directory, task_stack, saved_rsp, true));
    assert(context.active() && !context.returning());
    assert(!context.arm(0, ticket, directory, task_stack, saved_rsp, true));
    assert(!context.complete_return(0, ticket, saved_rsp, true));
    auto stale = ticket;
    ++stale.generation;
    assert(!context.begin_return(0, stale, directory, 0x303000, true, destination));
    assert(!context.begin_return(1, ticket, directory, 0x303000, true, destination));
    assert(!context.begin_return(0, ticket, directory + 4096, 0x303000, true, destination));
    assert(!context.begin_return(0, ticket, directory, saved_rsp, true, destination));
    assert(!context.begin_return(0, ticket, directory, 0x303000, false, destination));
    assert(destination == 0);
    assert(context.begin_return(0, ticket, directory, 0x303000, true, destination));
    assert(destination == saved_rsp && context.returning());
    assert(!context.begin_return(0, ticket, directory, 0x303000, true, destination));
    assert(!context.complete_return(0, ticket, 0x303000, true));
    assert(!context.complete_return(0, stale, saved_rsp, true));
    assert(!context.complete_return(0, ticket, saved_rsp, false));
    assert(context.complete_return(0, ticket, saved_rsp, true));
    assert(!context.active() && !context.returning());
    assert(!context.complete_return(0, ticket, saved_rsp, true));
    std::puts("[PASS] Owner identity, dispatch generation, directory and two-stage return contract");
}

static void independent_contexts() {
    Context contexts[CpuCapacity];
    std::thread workers[CpuCapacity];
    for (uint32_t cpu = 0; cpu < CpuCapacity; ++cpu) {
        const uintptr_t base = 0x100000ULL + uintptr_t(cpu) * 0x10000ULL;
        assert(contexts[cpu].prepare(cpu, {base, base + 0x4000}));
    }
    for (uint32_t cpu = 0; cpu < CpuCapacity; ++cpu) {
        workers[cpu] = std::thread([&, cpu] {
            const uintptr_t base = 0x100000ULL + uintptr_t(cpu) * 0x10000ULL;
            const uintptr_t directory = 0x400000ULL + uintptr_t(cpu) * 4096;
            auto& context = contexts[cpu];
            for (uint64_t round = 1; round <= 10000; ++round) {
                const DispatchTicket ticket{{cpu, 1}, cpu, round};
                const uintptr_t saved = base + 0x3FC8;
                uintptr_t destination = 0;
                assert(context.arm(cpu, ticket, directory, {base + 0x4000, base + 0x8000}, saved, true));
                assert(context.begin_return(cpu, ticket, directory, base + 0x7000, true, destination));
                assert(destination == saved);
                assert(context.complete_return(cpu, ticket, saved, true));
                assert(!context.active());
            }
        });
    }
    for (auto& worker : workers) worker.join();
    std::puts("[PASS] Eight independent CPU return contexts; 80000 lifecycles");
}

int main() {
    stack_validation();
    return_lifecycle();
    independent_contexts();
    std::puts("[PASS] AMD64 scheduler return metadata host acceptance 3/3");
}
