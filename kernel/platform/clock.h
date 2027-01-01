#ifndef YUANXIANGOS_PLATFORM_CLOCK_H
#define YUANXIANGOS_PLATFORM_CLOCK_H

#include <stdint.h>
#include "../port.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Platform {

// Platform monotonic clock, independent of process scheduling.
// The initial backend is the legacy PIT channel 0 at nominal 100 Hz.
// A future APIC/HPET backend must preserve this public time contract.
class Clock {
public:
    static constexpr uint32_t TickHz = 100;
    static constexpr uint32_t TickMilliseconds = 1000u / TickHz;
    static constexpr uint32_t PitInputHz = 1193182u;
    static constexpr uint16_t PitDivisor = (PitInputHz + TickHz / 2u) / TickHz;

    static bool initialize() {
        const auto flags = X86::save_and_disable_interrupts();
        if (!initialized_) {
            ticks_ = 0;
            outb(0x43, 0x34);
            outb(0x40, static_cast<uint8_t>(PitDivisor));
            outb(0x40, static_cast<uint8_t>(PitDivisor >> 8));
            initialized_ = true;
        }
        X86::restore_interrupts(flags);
        return true;
    }

    static bool ready() { return initialized_; }

    // Called exactly once from the platform timer interrupt path.
    static void on_timer_interrupt() {
        if (initialized_) ++ticks_;
    }

    // The 32-bit view preserves the existing kernel and userspace ABI.
    // Interrupt exclusion makes the 64-bit snapshot coherent on i386 too.
    static uint64_t ticks64() {
        const auto flags = X86::save_and_disable_interrupts();
        const uint64_t value = ticks_;
        X86::restore_interrupts(flags);
        return value;
    }
    static uint32_t ticks() { return static_cast<uint32_t>(ticks64()); }
    static uint32_t milliseconds32() { return ticks() * TickMilliseconds; }
    static uint64_t milliseconds64() { return ticks64() * TickMilliseconds; }

    // Wrap-safe elapsed time for existing bounded 32-bit deadlines.
    static constexpr uint32_t elapsed_ticks(uint32_t start, uint32_t now) {
        return now - start;
    }
    static constexpr bool expired(uint32_t start, uint32_t now, uint32_t duration) {
        return elapsed_ticks(start, now) >= duration;
    }
    static constexpr uint32_t milliseconds_to_ticks(uint32_t milliseconds) {
        return milliseconds / TickMilliseconds + (milliseconds % TickMilliseconds != 0);
    }
    static constexpr bool arithmetic_self_test() {
        return elapsed_ticks(0xfffffff0u, 0x10u) == 32u &&
               expired(0xfffffff0u, 0x10u, 32u) &&
               !expired(0xfffffff0u, 0x10u, 33u) &&
               milliseconds_to_ticks(0) == 0 &&
               milliseconds_to_ticks(1) == 1 &&
               milliseconds_to_ticks(10) == 1 &&
               milliseconds_to_ticks(11) == 2 &&
               milliseconds_to_ticks(500) == 50 &&
               milliseconds_to_ticks(UINT32_MAX) == 429496730u;
    }

private:
    inline static volatile uint64_t ticks_ = 0;
    inline static bool initialized_ = false;
};

static_assert(Clock::PitDivisor == 11932, "Preserve the existing PIT timing");
static_assert(Clock::arithmetic_self_test(), "Clock arithmetic and wraparound");

}
#endif
