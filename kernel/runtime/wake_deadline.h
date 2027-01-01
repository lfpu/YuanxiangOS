#ifndef YUANXIANGOS_RUNTIME_WAKE_DEADLINE_H
#define YUANXIANGOS_RUNTIME_WAKE_DEADLINE_H

#include <stdint.h>

namespace YuanxiangOS::Runtime {

// All values are conservative remaining durations in nanoseconds.
// A missing provider must retain its known polling interval, never silently
// disappear from the wake plan. No hardware authorization is implied.
enum class WakeSource : uint8_t {
    ProcessWait, Network, Storage, Serial, Presentation,
    Logging, Maintenance, Watchdog, ClockReference, Count
};

class WakeDeadline {
public:
    static constexpr uint64_t PeriodicNs=10000000ULL;
    static constexpr uint32_t SourceCount=static_cast<uint32_t>(WakeSource::Count);
    static constexpr uint32_t AllSources=(1u<<SourceCount)-1u;

    struct Plan {
        uint64_t delay_ns=0;
        uint32_t limiting_sources=0;
        uint32_t missing_sources=0;
        bool complete=false;
        bool immediate=false;
    };

    bool constrain(WakeSource source,uint64_t remaining_ns) noexcept {
        const uint32_t index=static_cast<uint32_t>(source);
        if (index>=SourceCount) return false;
        const uint32_t bit=1u<<index;
        if (!(known_&bit) || remaining_ns<bounds_[index]) bounds_[index]=remaining_ns;
        known_|=bit;
        return true;
    }

    bool no_deadline(WakeSource source) noexcept {
        // The caller must independently establish that this provider has
        // no pending timed work. This does not assert IRQ delivery readiness.
        return constrain(source,UINT64_MAX);
    }

    bool require_polling(WakeSource source) noexcept {
        return constrain(source,PeriodicNs);
    }

    Plan plan() const noexcept {
        Plan result{};
        result.delay_ns=UINT64_MAX;
        result.missing_sources=AllSources&~known_;
        result.complete=!result.missing_sources;
        for (uint32_t index=0;index<SourceCount;++index) {
            const uint32_t bit=1u<<index;
            const uint64_t bound=(known_&bit) ? bounds_[index] : PeriodicNs;
            if (bound<result.delay_ns) {
                result.delay_ns=bound;
                result.limiting_sources=bit;
            } else if (bound==result.delay_ns) {
                result.limiting_sources|=bit;
            }
        }
        result.immediate=result.delay_ns==0;
        return result;
    }

    // A scheduler tick may be arbitrarily close to its next boundary.
    // Convert without assuming a full tick remains before that boundary.
    static constexpr uint64_t tick_deadline(uint32_t remaining_ticks) noexcept {
        return remaining_ticks ? uint64_t(remaining_ticks-1u)*PeriodicNs : 0;
    }

    static constexpr uint64_t remaining(uint64_t start,uint64_t now,uint64_t interval) noexcept {
        if (now<start || now==UINT64_MAX) return 0;
        const uint64_t elapsed=now-start;
        return elapsed>=interval ? 0 : interval-elapsed;
    }

private:
    uint32_t known_=0;
    uint64_t bounds_[SourceCount]{};
};

}
#endif
