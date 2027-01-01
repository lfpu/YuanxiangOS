#include "../../kernel/arch/x86/ap_preempt_context64.h"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace X=YuanxiangOS::X86;
namespace C=X::ApPreemptContext64;
namespace T=YuanxiangOS::Platform::SmpTimerContract;
constexpr uintptr_t Code=YuanxiangOS::Memory::Paging64::UserStart;
constexpr uintptr_t Stack=Code+8192;
constexpr uintptr_t Top=Stack+4096;
int main() {
    X::InterruptFrame64 f{};
    f.cs=0x1b; f.ss=0x23; f.rip=Code+16; f.rsp=Top-24;
    f.rflags=0x247; f.int_no=T::Vector;
    f.rax=123; f.rbx=456; f.r15=789;
    X::UserContext64 context{};
    auto capture=[&]() { return C::capture(f,context,Code,Code+4096,Stack,Top); };
    assert(capture());
    assert(context.rax==123 && context.rbx==456 && context.r15==789);
    assert(context.rflags==0x247 && context.rip==f.rip && context.rsp==f.rsp);
    assert(C::valid(context,Code,Code+4096,Stack,Top));
    assert(!X::ApUserContext64::valid(context,Code,Code+4096,Stack,Top));
    const auto original=context;
    f.int_no=128; assert(!capture());
    f.int_no=T::Vector; f.err_code=1; assert(!capture());
    f.err_code=0; f.rflags=2; assert(!capture());
    f.rflags=0x3202; assert(!capture());
    f.rflags=0x302; assert(!capture());
    f.rflags=0x202; f.cs=8; assert(!capture());
    f.cs=0x1b; f.rip=Code+4096; assert(!capture());
    assert(std::memcmp(&context,&original,sizeof(context))==0);
    std::puts("[PASS] IF-enabled timer interrupt context capture and restoration policy");
    std::puts("[PASS] Software traps, kernel frames and unsafe flags rejected");
    std::puts("[PASS] Existing cooperative IF-disabled context policy unchanged");
}
