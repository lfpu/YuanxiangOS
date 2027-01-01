#include "../../kernel/platform/smp_timer_contract.h"
#include <cassert>
#include <cstdio>

namespace T = YuanxiangOS::Platform::SmpTimerContract;
namespace E = YuanxiangOS::Platform::ApicTimerEncoding;
int main() {
    const T::Snapshot original{E::Mask,0,0,0};
    assert(T::eligible(original));
    assert(!T::eligible({0,0,0,0}));
    assert(!T::eligible({E::Mask|E::TscDeadline,0,0,0}));
    assert(!T::eligible({E::Mask,4,0,0}));
    assert(!T::eligible({E::Mask,0,1,0}));
    assert(!T::eligible({E::Mask,0,0,1}));
    assert(!T::eligible({UINT32_MAX,0,0,0}));
    assert(T::stopped({T::Masked,T::Divisor,0,0}));
    assert(!T::stopped({T::Armed,T::Divisor,0,0}));
    assert(T::armed({T::Armed,T::Divisor,T::InitialCount,T::InitialCount}));
    assert(T::armed({T::Armed,T::Divisor,T::InitialCount,0}));
    assert(!T::armed({T::Armed,T::Divisor,T::InitialCount,UINT32_MAX}));
    assert(!T::armed({T::Armed|E::Periodic,T::Divisor,T::InitialCount,1}));
    assert(!T::armed({T::Masked,T::Divisor,T::InitialCount,1}));
    assert(T::restored(original,original));
    assert(!T::restored(original,{E::Mask,1,0,0}));
    assert(!T::restored(original,{E::Mask,0,0,1}));
    std::puts("[PASS] Dedicated AP one-shot timer vector and encoding");
    std::puts("[PASS] Unsafe active or deadline timer takeover rejected");
    std::puts("[PASS] Armed, masked stopped and restored register contracts");
}
