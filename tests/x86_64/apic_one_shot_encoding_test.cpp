#include "../../kernel/platform/apic_timer_encoding.h"
#include <cassert>
#include <cstdio>

namespace E=YuanxiangOS::Platform::ApicTimerEncoding;

int main() {
    constexpr uint64_t counts=6250000, sample=100000000;
    for (uint64_t delay=1000;delay<=1000000000ULL;delay+=100003) {
        const uint32_t encoded=E::one_shot_count(counts,sample,delay);
        assert(encoded);
        assert(uint64_t(encoded)*sample<=counts*delay);
        assert(uint64_t(encoded+1u)*sample>counts*delay);
    }
    assert(E::one_shot_count(UINT32_MAX,1000000000ULL,1000000000ULL)==UINT32_MAX);
    assert(E::one_shot_count(UINT32_MAX,999999999ULL,1000000000ULL)==0);
    assert(E::one_shot_count(1,1000000000ULL,1)==0);
    assert(E::encode_lvt(0x40,false,false)==0x40u);
    assert(E::encode_lvt(0x40,true,false)==0x10040u);
    std::puts("[PASS] Bounded one-shot count, early rounding and overflow rejection");
}
