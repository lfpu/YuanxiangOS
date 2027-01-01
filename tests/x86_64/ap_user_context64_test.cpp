#include "../../kernel/arch/x86/ap_user_context64.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace X = YuanxiangOS::X86;
namespace C = X::ApUserContext64;
namespace P = YuanxiangOS::Memory::Paging64;
constexpr uintptr_t Code = P::UserStart;
constexpr uintptr_t Stack = Code + 8192;
constexpr uintptr_t Top = Stack + 4096;

int main() {
    X::InterruptFrame64 frame{};
    frame.r15=15; frame.r14=14; frame.r13=13; frame.r12=12;
    frame.r11=11; frame.r10=10; frame.r9=9; frame.r8=8;
    frame.rdi=7; frame.rsi=6; frame.rbp=5; frame.rbx=4;
    frame.rdx=3; frame.rcx=2; frame.rax=1;
    frame.int_no=128;
    frame.cs=0x1b; frame.ss=0x23;
    frame.rip=Code+16; frame.rsp=Top-32;
    frame.rflags=0xcd7;
    X::UserContext64 saved{};
    assert(C::capture(frame,saved,Code,Code+4096,Stack,Top));
    assert(C::valid(saved,Code,Code+4096,Stack,Top));
    const X::UserContext64 expected{15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,Code+16,Top-32,0xcd7};
    assert(std::memcmp(&saved,&expected,sizeof(saved))==0);
    const auto original=saved;
    frame.int_no=14;
    assert(!C::capture(frame,saved,Code,Code+4096,Stack,Top));
    frame.int_no=128; frame.err_code=1;
    assert(!C::capture(frame,saved,Code,Code+4096,Stack,Top));
    frame.err_code=0; frame.cs=8;
    assert(!C::capture(frame,saved,Code,Code+4096,Stack,Top));
    frame.cs=0x1b; frame.rflags=0x202;
    assert(!C::capture(frame,saved,Code,Code+4096,Stack,Top));
    frame.rflags=2; frame.rsp=Stack-1;
    assert(!C::capture(frame,saved,Code,Code+4096,Stack,Top));
    assert(std::memcmp(&saved,&original,sizeof(saved))==0);
    frame={};
    assert(std::memcmp(&saved,&expected,sizeof(saved))==0);
    saved.rflags|=0x200;
    assert(!C::valid(saved,Code,Code+4096,Stack,Top));
    saved=expected; saved.rip=Code+4096;
    assert(!C::valid(saved,Code,Code+4096,Stack,Top));
    saved=expected; saved.rsp=Top+1;
    assert(!C::valid(saved,Code,Code+4096,Stack,Top));
    assert(C::sanitize_flags(UINT64_MAX)==0xcd7);
    std::puts("[PASS] All fifteen integer registers, RIP, RSP and permitted RFLAGS captured");
    std::puts("[PASS] Invalid trap contexts rejected without changing persistent state");
    std::puts("[PASS] Saved context independent from source interrupt frame lifetime");
}
