#include "../../kernel/arch/x86/ap_fpu_preempt_state64.h"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace F=YuanxiangOS::X86::FpuContext64;
namespace P=YuanxiangOS::X86::ApFpuPreemptState64;
int main() {
    F::Image initial{},actual{},odd{};
    constexpr uint32_t mask=F::FallbackMxcsrMask;
    assert(F::initialize(initial,mask));
    for (uint32_t i=0;i<256;++i) initial.bytes[160+i]=static_cast<uint8_t>(i*37u+17u);
    for (uint32_t i=0;i<80;++i) initial.bytes[32+i]=static_cast<uint8_t>(i*13u);
    odd=initial;
    for (uint32_t i=0;i<16;++i) odd.bytes[P::Xmm0+i]^=initial.bytes[P::Xmm15+i];
    assert(P::expected(initial,0,false,mask,actual));
    assert(std::memcmp(&actual,&initial,sizeof(actual))==0);
    assert(P::expected(initial,1,true,mask,actual));
    assert(std::memcmp(&actual,&initial,sizeof(actual))==0);
    assert(P::expected(initial,1,false,mask,actual));
    assert(std::memcmp(&actual,&odd,sizeof(actual))==0);
    assert(P::expected(initial,2,true,mask,actual));
    assert(std::memcmp(&actual,&odd,sizeof(actual))==0);
    assert(P::expected(initial,2,false,mask,actual));
    assert(std::memcmp(&actual,&initial,sizeof(actual))==0);
    assert(P::expected(initial,UINT64_MAX,false,mask,actual));
    assert(std::memcmp(&actual,&odd,sizeof(actual))==0);
    assert(!P::expected(initial,0,true,mask,actual));
    assert(std::memcmp(&actual,&odd,sizeof(actual))==0);
    auto invalid=initial;
    F::write32(invalid,24,UINT32_MAX);
    assert(!P::expected(invalid,1,false,mask,actual));
    assert(std::memcmp(&actual,&odd,sizeof(actual))==0);
    std::puts("[PASS] Expected SSE state at every asynchronous instruction boundary");
    std::puts("[PASS] Persistent x87 and remaining XMM state preserved");
    std::puts("[PASS] Invalid progress and MXCSR rejected without modifying output");
}
