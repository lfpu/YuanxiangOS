#ifndef YUANXIANGOS_PLATFORM_MONOTONIC_DEADLINE_H
#define YUANXIANGOS_PLATFORM_MONOTONIC_DEADLINE_H

#include <stdint.h>
#include "clock.h"
#if defined(__x86_64__)
#include "clock_source.h"
#endif

namespace YuanxiangOS::Platform {

// Elapsed-time deadlines are independent of scheduler quantum accounting.
// Callers must retain bounded polling budgets for early boot and stalled clocks.
class MonotonicDeadline {
public:
    explicit MonotonicDeadline(uint32_t milliseconds)
        : start_(now()), duration_(milliseconds) {}

    bool expired() const {
        return elapsed_at_least(start_, now(), duration_);
    }

    static constexpr bool elapsed_at_least(uint32_t start, uint32_t current,
                                           uint32_t duration) {
        return uint32_t(current - start) >= duration;
    }

private:
    static uint32_t now() {
#if defined(__x86_64__)
        return static_cast<uint32_t>(ClockSource::milliseconds());
#else
        return Clock::milliseconds32();
#endif
    }

    uint32_t start_;
    uint32_t duration_;
};

static_assert(MonotonicDeadline::elapsed_at_least(100, 600, 500));
static_assert(!MonotonicDeadline::elapsed_at_least(100, 599, 500));
static_assert(MonotonicDeadline::elapsed_at_least(0xfffffff0u, 0x10u, 32));
static_assert(!MonotonicDeadline::elapsed_at_least(0xfffffff0u, 0x10u, 33));
static_assert(MonotonicDeadline::elapsed_at_least(0, 0, 0));

}
#endif
