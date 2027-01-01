#include "../../kernel/arch/x86/process_fpu64.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace P=YuanxiangOS::X86::ProcessFpu64;
namespace F=YuanxiangOS::X86::FpuContext64;
int main() {
    P::Context first{},second{};
    assert(!first.compatible(P::TrustedMask));
    assert(first.initialize());
    assert(second.initialize());
    assert(!first.initialize());
    assert(first.compatible(P::TrustedMask));
    assert(second.compatible(0xffffu));
    assert(reinterpret_cast<uintptr_t>(&first.image)%16==0);
    assert(!first.compatible(0));
    assert(!first.compatible(P::TrustedMask & ~0x2000u));
    assert(F::read32(first.image,24)==F::DefaultMxcsr);
    for (unsigned i=32;i<416;++i) assert(first.image.bytes[i]==0);
    for (unsigned i=160;i<416;++i) first.image.bytes[i]=static_cast<uint8_t>(i+17);
    for (unsigned i=160;i<416;++i) assert(second.image.bytes[i]==0);
    assert(!first.initialize());
    assert(first.image.bytes[160]==177);
    F::write32(first.image,24,0xffffffffu);
    assert(!first.compatible(P::TrustedMask));
    assert(second.compatible(P::TrustedMask));
    P::Context uninitialized{};
    assert(!uninitialized.authorize(0));
    assert(!second.authorized);
    assert(!second.authorize(1));
    assert(!second.authorize(UINT32_MAX));
    assert(!second.authorized);
    assert(second.authorize(0));
    assert(second.authorized);
    assert(!second.authorize(0));
    assert(!first.authorized);
    P::CpuSession session;
    assert(!session.enter(first));
    assert(!session.active());
    assert(!session.leave(first));
    std::puts("[PASS] Persistent process FPU image initialization and alignment");
    std::puts("[PASS] Independent process state and duplicate initialization rejection");
    std::puts("[PASS] Trusted MXCSR compatibility and invalid state rejection");
    std::puts("[PASS] Inactive CPU session rejects invalid departure");
    std::puts("[PASS] Default-deny FPU authorization and pre-dispatch-only grant");
    return 0;
}
