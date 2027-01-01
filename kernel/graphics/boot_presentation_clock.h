#ifndef YUANXIANGOS_BOOT_PRESENTATION_CLOCK_H
#define YUANXIANGOS_BOOT_PRESENTATION_CLOCK_H

#include <stdint.h>
#include "../platform/clock_source.h"
#include "../platform/clock.h"

// Presentation-local timing only. Does not own or configure any timer,
// interrupt controller, scheduler clock or hardware resource.
namespace YuanxiangOS::BootPresentation {

class PresentationClock {
    uint64_t frequency_ = 0;
    uint64_t origin_ = 0;
    uint64_t clock_origin_ = 0;
    uint64_t last_ = 0;
    bool runtime_clock_ = false;
    bool early_ticks_ = false;
    uint64_t runtime_epoch_ = 0;

    struct Registers { uint32_t a, b, c, d; };

    static Registers cpuid(uint32_t leaf) {
        Registers r{};
        asm volatile("cpuid" : "=a"(r.a), "=b"(r.b), "=c"(r.c), "=d"(r.d) : "a"(leaf), "c"(0u));
        return r;
    }

    static uint64_t counter() {
        uint32_t lo, hi;
        asm volatile("lfence; rdtsc; lfence" : "=a"(lo), "=d"(hi) : : "memory");
        return (uint64_t(hi) << 32) | lo;
    }

public:
    bool initialize() {
        frequency_ = origin_ = clock_origin_ = last_ = 0;
        runtime_clock_ = early_ticks_ = false;
        runtime_epoch_ = 0;
        if (cpuid(0).a < 0x15u) return false;
        if ((cpuid(1).d & (1u << 4)) == 0) return false;
        if (cpuid(0x80000000u).a < 0x80000007u) return false;
        if ((cpuid(0x80000007u).d & (1u << 8)) == 0) return false;
        const auto ratio = cpuid(0x15u);
        if (!ratio.a || !ratio.b || !ratio.c) return false;
        const uint64_t hz = uint64_t(ratio.c) * ratio.b / ratio.a;
        if (hz < 1000000ULL || hz > 10000000000ULL) return false;
        frequency_ = hz;
        origin_ = counter();
        return true;
    }

    bool available() const { return frequency_ != 0 || runtime_clock_ || early_ticks_; }

    // The existing platform clock starts during process initialization.
    // Consume only actual delivered ticks, never infer missing PIT periods.
    void observe_early_ticks() {
        if (!frequency_ && !runtime_clock_ && Platform::Clock::ready()) {
            early_ticks_ = true;
        }
    }
    bool early_counter_available() const { return frequency_ != 0; }

    // Called only after existing ClockSource initialization and IRQ enablement.
    void use_runtime_clock() {
        if (runtime_clock_ || frequency_) return;
        runtime_epoch_ = milliseconds();
        clock_origin_ = Platform::ClockSource::milliseconds();
        runtime_clock_ = true;
        early_ticks_ = false;
    }

    uint64_t milliseconds() {
        uint64_t value = last_;
        if (frequency_) {
            const uint64_t current = counter();
            if (current < origin_) return last_;
            const uint64_t delta = current - origin_;
            const uint64_t seconds = delta / frequency_;
            // Saturate safely rather than overflow during abnormal boot stalls.
            if (seconds > UINT64_MAX / 2000ULL) return last_;
            value = seconds * 1000ULL + (delta % frequency_) * 1000ULL / frequency_;
        } else if (runtime_clock_) {
            const uint64_t current = Platform::ClockSource::milliseconds();
            if (current >= clock_origin_) {
                const uint64_t delta = current - clock_origin_;
                value = delta > UINT64_MAX - runtime_epoch_ ? UINT64_MAX : runtime_epoch_ + delta;
            }
        } else if (early_ticks_) {
            value = Platform::Clock::milliseconds64();
        }
        if (value > last_) last_ = value;
        return last_;
    }
};

}
#endif
