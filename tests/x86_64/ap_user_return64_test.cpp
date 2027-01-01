#include "../../kernel/arch/x86/ap_user_return64.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

namespace U = YuanxiangOS::X86::ApUserReturn64;
namespace R = YuanxiangOS::X86::SchedulerReturn64;
namespace P = YuanxiangOS::Memory::Paging64;
using YuanxiangOS::X86::InterruptFrame64;

int main() {
    const R::StackRange kernel{0x200000, 0x204000};
    const R::StackRange trap{0x300000, 0x304000};
    assert(U::valid_return_stack(kernel, kernel.top - 56));
    assert(!U::valid_return_stack(kernel, kernel.top - 8));
    assert(!U::valid_return_stack(kernel, kernel.top - 64));
    assert(!U::valid_return_stack(kernel, trap.top - 56));
    assert(!U::valid_return_stack(kernel, UINTPTR_MAX - 7));
    assert(U::valid_trap_frame(trap, trap.top - sizeof(InterruptFrame64)));
    assert(!U::valid_trap_frame(trap, trap.top - sizeof(InterruptFrame64) - 16));
    assert(!U::valid_trap_frame(trap, kernel.top - sizeof(InterruptFrame64)));
    constexpr uintptr_t code = P::UserStart;
    constexpr uintptr_t stack = code + 8192;
    InterruptFrame64 f{};
    f.cs = 0x1b;
    f.ss = 0x23;
    f.rflags = 2;
    f.rip = code + 2;
    f.rsp = stack + 4096;
    auto valid = [&]() { return U::valid_user_frame(f, code, code + 4096, stack, stack + 4096); };
    assert(valid());
    f.cs = 8;
    assert(!valid());
    f.cs = 0x1b;
    f.ss = 0x10;
    assert(!valid());
    f.ss = 0x23;
    for (uint64_t flags : {0ULL, 0x102ULL, 0x202ULL, 0x3002ULL, 0x4002ULL, 0x20002ULL, 0x40002ULL}) {
        f.rflags = flags;
        assert(!valid());
    }
    f.rflags = 2;
    f.rsp = stack - 1;
    assert(!valid());
    f.rsp = stack + 4096;
    f.rip = code + 4096;
    assert(!valid());
    f.rip = code;
    assert(valid());
    assert(!U::valid_user_frame(f, code, code + 4096, code, code + 4096));
    assert(U::valid_error(128, 0));
    assert(U::valid_error(6, 0));
    assert(U::valid_error(7, 0));
    assert(U::valid_error(13, 0));
    assert(U::valid_error(14, 4));
    assert(U::valid_error(14, 5));
    assert(U::valid_error(14, 7));
    assert(!U::valid_error(14, 1));
    assert(!U::valid_error(14, 13));
    assert(!U::valid_error(128, 1));
    assert(!U::valid_error(32, 0));
    std::puts("[PASS] Private kernel return stack and exact RSP0 trap frame bounds");
    std::puts("[PASS] Ring3 selectors, flags, code and user stack range validation");
    std::puts("[PASS] Restricted vectors and normalized exception error policy");
}
