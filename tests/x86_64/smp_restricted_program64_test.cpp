#include "../../kernel/process/smp_restricted_program64.h"
#include <cassert>
#include <cstdio>

namespace P=YuanxiangOS::Process::RestrictedProgram64;
namespace X=YuanxiangOS::X86;
using namespace YuanxiangOS;
constexpr uintptr_t Code=Memory::Paging64::UserStart;
constexpr uintptr_t Stack=Code+8192;
constexpr uintptr_t Top=Stack+4096;

static X::InterruptFrame64 frame_from(const X::UserContext64& c) {
    return {c.r15,c.r14,c.r13,c.r12,c.r11,c.r10,c.r9,c.r8,
            c.rdi,c.rsi,c.rbp,c.rbx,c.rdx,c.rcx,c.rax,
            Platform::SmpTimerContract::Vector,0,c.rip,0x1b,c.rflags,c.rsp,0x23};
}

int main() {
    const auto previous=P::initial(Code,Top-32);
    auto f=frame_from(previous);
    X::UserContext64 result{};
    assert(P::capture(f,previous,Code,Stack,Top,result));
    f.rax=100; f.rbx=99; f.rip=Code+3;
    assert(P::capture(f,previous,Code,Stack,Top,result));
    assert(result.rax==100 && result.rbx==99 && result.rip==Code+3);
    const auto resumed=result;
f.rip=Code+P::AfterXor; f.rbx=99;
assert(P::capture(f,resumed,Code,Stack,Top,result));
f.rip=Code+P::AfterMov; f.rbx=100;
assert(P::capture(f,resumed,Code,Stack,Top,result));
    f.rip=Code; f.rax=200; f.rbx=200;
    assert(P::capture(f,resumed,Code,Stack,Top,result));
    const auto good=f;
    for (uint32_t n=0;n<10;++n) {
        f=good;
        switch(n) {
            case 0: f.int_no=128; break;
            case 1: f.err_code=1; break;
            case 2: f.rflags&=~P::InterruptFlag; break;
            case 3: f.cs=8; break;
            case 4: f.rip=Code+1; break;
case 5: f.rip=Code+sizeof(P::Program); break;
            case 6: --f.rbx; break;
            case 7: ++f.r12; break;
            case 8: f.rsp-=8; break;
            case 9: f.rax=99; f.rbx=99; break;
        }
        result.rax=0x12345678;
        assert(!P::capture(f,resumed,Code,Stack,Top,result));
        assert(result.rax==0x12345678);
    }
    f=frame_from(previous);
f.rip=Code+P::AfterInc;
f.rax=0; f.rbx=UINT64_MAX;
assert(!P::capture(f,previous,Code,Stack,Top,result));
f.rip=Code+P::AfterXor;
assert(!P::capture(f,previous,Code,Stack,Top,result));
std::puts("[PASS] Restricted integer/SSE process context: 5 valid captures, 12 negative cases");
}
