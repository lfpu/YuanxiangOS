#ifndef YUANXIANGOS_PLATFORM_CLOCK_SOURCE_H
#define YUANXIANGOS_PLATFORM_CLOCK_SOURCE_H
#include <stdint.h>

namespace YuanxiangOS::Platform::ClockSource {

// ClockSource provides elapsed monotonic time. It does not generate
// interrupts and does not control process scheduling or the existing ticks ABI.
enum class Backend : uint8_t {
    Pit,
    Hpet
};

// Initialization is performed once before entering the system runtime.
// HPET is opt-in and must pass independent counter validation.
// A rejected HPET request retains the PIT time source.
bool initialize(bool request_hpet);
void configure_from_boot();
// Boot-time cross-check against independent PIT interrupt ticks.
bool verify();
Backend backend();
#if defined(YUANXIANGOS_CLOCK_SOURCE_FAULT_FIXTURE)
void fault_test_poll();
#endif
uint64_t nanoseconds();
inline uint64_t microseconds() { return nanoseconds() / 1000ULL; }
inline uint64_t milliseconds() { return nanoseconds() / 1000000ULL; }

}
#endif
