#ifndef YUANXIANGOS_PLATFORM_CLOCK_SOURCE_MATH_H
#define YUANXIANGOS_PLATFORM_CLOCK_SOURCE_MATH_H
#include <stdint.h>

namespace YuanxiangOS::Platform::ClockSourceMath {

constexpr uint32_t FemtosecondsPerNanosecond = 1000000u;
constexpr uint32_t MaximumHpetPeriod = 100000000u;

constexpr bool valid_period(uint32_t period_fs) {
    return period_fs != 0 && period_fs <= MaximumHpetPeriod;
}

// Convert elapsed hardware counts to nanoseconds without overflowing an
// intermediate multiplication or requiring 128-bit division support.
// Saturate if the final nanosecond value exceeds uint64_t capacity.
constexpr uint64_t to_nanoseconds(uint64_t counts, uint32_t period_fs) {
    if (!valid_period(period_fs)) return 0;
    const uint64_t whole = counts / FemtosecondsPerNanosecond;
    const uint64_t remainder = counts % FemtosecondsPerNanosecond;
    if (whole > UINT64_MAX / period_fs) return UINT64_MAX;
    const uint64_t major = whole * period_fs;
    const uint64_t minor = remainder * period_fs / FemtosecondsPerNanosecond;
    return minor > UINT64_MAX - major ? UINT64_MAX : major + minor;
}

constexpr uint64_t elapsed(uint64_t start, uint64_t now) {
    return now - start;
}

constexpr uint64_t pit_nanoseconds(uint64_t ticks) {
    constexpr uint64_t TickNanoseconds = 10000000ULL;
    return ticks > UINT64_MAX / TickNanoseconds ? UINT64_MAX : ticks * TickNanoseconds;
}

constexpr bool self_test() {
    return !valid_period(0) &&
           !valid_period(100000001u) &&
           valid_period(1) &&
           valid_period(100000000u) &&
           to_nanoseconds(0, 10000000u) == 0 &&
           to_nanoseconds(1, 10000000u) == 10 &&
           to_nanoseconds(100, 10000000u) == 1000 &&
           to_nanoseconds(100000000, 10000000u) == 1000000000ULL &&
           to_nanoseconds(1, 500000u) == 0 &&
           to_nanoseconds(2, 500000u) == 1 &&
           to_nanoseconds(3, 1500000u) == 4 &&
           to_nanoseconds(UINT64_MAX, 1000000u) == UINT64_MAX &&
           to_nanoseconds(UINT64_MAX, 100000000u) == UINT64_MAX &&
           to_nanoseconds(UINT64_MAX, 1u) == UINT64_MAX / 1000000ULL &&
           to_nanoseconds(100, 0) == 0 &&
           elapsed(UINT64_MAX - 7u, 8u) == 16u &&
           pit_nanoseconds(0) == 0 &&
           pit_nanoseconds(1) == 10000000ULL &&
           pit_nanoseconds(100) == 1000000000ULL &&
           pit_nanoseconds(UINT64_MAX) == UINT64_MAX;
}

static_assert(self_test(), "Clock source arithmetic, overflow and wraparound");
}
#endif
