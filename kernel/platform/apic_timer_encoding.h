#ifndef YUANXIANGOS_PLATFORM_APIC_TIMER_ENCODING_H
#define YUANXIANGOS_PLATFORM_APIC_TIMER_ENCODING_H
#include <stdint.h>

namespace YuanxiangOS::Platform::ApicTimerEncoding {

constexpr uint32_t LvtTimer = 0x320;
constexpr uint32_t InitialCount = 0x380;
constexpr uint32_t CurrentCount = 0x390;
constexpr uint32_t DivideConfig = 0x3e0;
constexpr uint32_t Mask = 1u << 16;
constexpr uint32_t Periodic = 1u << 17;
constexpr uint32_t TscDeadline = 1u << 18;
constexpr uint32_t LvtWritable = 0x000700ffu;
constexpr uint32_t DivideWritable = 0x0bu;
constexpr uint32_t Invalid = UINT32_MAX;

constexpr uint32_t encode_divisor(uint32_t divisor) {
    switch (divisor) {
        case 1: return 0x0b;
        case 2: return 0x00;
        case 4: return 0x01;
        case 8: return 0x02;
        case 16: return 0x03;
        case 32: return 0x08;
        case 64: return 0x09;
        case 128: return 0x0a;
        default: return Invalid;
    }
}

constexpr bool valid_vector(uint32_t vector) {
    return vector >= 48 && vector < 255 && vector != 128;
}

constexpr uint32_t encode_lvt(uint32_t vector, bool masked, bool periodic) {
    if (!valid_vector(vector)) return Invalid;
    return vector | (masked ? Mask : 0u) | (periodic ? Periodic : 0u);
}

constexpr bool lvt_matches(uint32_t expected, uint32_t observed) {
    return expected != Invalid && observed != Invalid &&
           ((expected ^ observed) & LvtWritable) == 0;
}

// Calibration measures the already divided LAPIC counter rate.
// Compute a periodic initial count using nearest-integer rounding.
constexpr uint32_t periodic_count(uint64_t elapsed_counts, uint64_t elapsed_ns,
                                  uint32_t frequency) {
    if (!elapsed_counts || elapsed_counts > UINT32_MAX || !elapsed_ns ||
        !frequency || frequency > 1000000u || elapsed_ns > UINT64_MAX / frequency)
        return 0;
    const uint64_t denominator = elapsed_ns * frequency;
    const uint64_t numerator = elapsed_counts * 1000000000ULL;
    const uint64_t whole = numerator / denominator;
    const uint64_t remainder = numerator % denominator;
    const uint64_t rounded = whole + (remainder >= denominator / 2ULL + denominator % 2ULL ? 1ULL : 0ULL);
    return rounded && rounded <= UINT32_MAX ? static_cast<uint32_t>(rounded) : 0;
}

// Single-shot encoding rounds toward an earlier wake, never later.
// Bound the supported diagnostic interval to one second so the product
// fits uint64_t without requiring freestanding 128-bit division helpers.
constexpr uint32_t one_shot_count(uint64_t elapsed_counts,uint64_t elapsed_ns,
                                  uint64_t delay_ns) {
    if (!elapsed_counts || elapsed_counts>UINT32_MAX || !elapsed_ns ||
        !delay_ns || delay_ns>1000000000ULL) return 0;
    const uint64_t count=elapsed_counts*delay_ns/elapsed_ns;
    return count && count<=UINT32_MAX ? static_cast<uint32_t>(count) : 0;
}

static_assert(one_shot_count(6250000,100000000,5000000)==312500u);
static_assert(one_shot_count(6250000,100000000,20000000)==1250000u);
static_assert(one_shot_count(3,10,9)==2u);
static_assert(one_shot_count(1,100,1)==0u);
static_assert(one_shot_count(0,100,10)==0u);
static_assert(one_shot_count(100,0,10)==0u);
static_assert(one_shot_count(100,10,0)==0u);
static_assert(one_shot_count(100,10,1000000001ULL)==0u);
static_assert(one_shot_count(UINT32_MAX,1,1000000000ULL)==0u);
static_assert(one_shot_count(UINT64_MAX,100,10)==0u);

static_assert(encode_divisor(1) == 0x0b);
static_assert(encode_divisor(2) == 0x00);
static_assert(encode_divisor(4) == 0x01);
static_assert(encode_divisor(8) == 0x02);
static_assert(encode_divisor(16) == 0x03);
static_assert(encode_divisor(32) == 0x08);
static_assert(encode_divisor(64) == 0x09);
static_assert(encode_divisor(128) == 0x0a);
static_assert(encode_divisor(0) == Invalid);
static_assert(encode_divisor(3) == Invalid);
static_assert(encode_divisor(256) == Invalid);
static_assert(encode_lvt(0x40, true, false) == 0x10040u);
static_assert(encode_lvt(0x40, false, true) == 0x20040u);
static_assert(encode_lvt(0x40, true, true) == 0x30040u);
static_assert(encode_lvt(32, true, true) == Invalid);
static_assert(encode_lvt(128, true, true) == Invalid);
static_assert(encode_lvt(255, true, true) == Invalid);
static_assert(encode_lvt(256, true, true) == Invalid);
static_assert(lvt_matches(0x30040u, 0x31040u));
static_assert(!lvt_matches(0x30040u, 0x20040u));
static_assert(!lvt_matches(0x30040u, 0x70040u));
static_assert(!lvt_matches(0x30040u, Invalid));
static_assert(periodic_count(6250000, 100000000, 100) == 625000u);
static_assert(periodic_count(100, 1000000000, 100) == 1u);
static_assert(periodic_count(150, 1000000000, 100) == 2u);
static_assert(periodic_count(149, 1000000000, 100) == 1u);
static_assert(periodic_count(1, 1000000000, 100) == 0u);
static_assert(periodic_count(0, 100000000, 100) == 0u);
static_assert(periodic_count(100, 0, 100) == 0u);
static_assert(periodic_count(100, 100000000, 0) == 0u);
static_assert(periodic_count(UINT64_MAX, 100000000, 100) == 0u);
static_assert(periodic_count(UINT32_MAX, 1, 100) == 0u);
static_assert(periodic_count(100, UINT64_MAX, 100) == 0u);

}
#endif
