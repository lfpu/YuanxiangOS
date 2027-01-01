#ifndef YUANXIANGOS_WATCHDOG_POLICY_H
#define YUANXIANGOS_WATCHDOG_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Services::Watchdog {

// This monitors main-context progress using the existing PIT IRQ route.
// It is not a hardware reset watchdog and cannot detect loss of all IRQs.
constexpr uint32_t StallThresholdTicks = 500;

struct Progress {
    uint32_t elapsed_ticks = 0;
    uint64_t stalls = 0;
    uint64_t recoveries = 0;
    bool armed = false;
    bool stalled = false;
    bool observed_tick = false;

    void checkpoint() {
        if (stalled && recoveries != UINT64_MAX) ++recoveries;
        stalled = false;
        elapsed_ticks = 0;
        armed = true;
    }

    void on_reference_tick() {
        if (!armed) return;
        observed_tick = true;
        if (elapsed_ticks < StallThresholdTicks) ++elapsed_ticks;
        if (elapsed_ticks == StallThresholdTicks && !stalled) {
            stalled = true;
            if (stalls != UINT64_MAX) ++stalls;
        }
    }
};

}
#endif
