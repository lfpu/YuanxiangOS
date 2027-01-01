#include "../../kernel/services/watchdog_policy.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Services::Watchdog;

int main() {
    Progress progress;
    for (uint32_t i = 0; i < 1000; ++i) progress.on_reference_tick();
    assert(!progress.armed && !progress.observed_tick);
    assert(!progress.stalled && progress.stalls == 0);
    progress.checkpoint();
    assert(progress.armed && !progress.observed_tick);
    for (uint32_t i = 0; i < StallThresholdTicks - 1; ++i) progress.on_reference_tick();
    assert(progress.observed_tick && !progress.stalled);
    assert(progress.elapsed_ticks == StallThresholdTicks - 1);
    progress.on_reference_tick();
    assert(progress.stalled && progress.stalls == 1);
    for (uint32_t i = 0; i < 1000; ++i) progress.on_reference_tick();
    assert(progress.elapsed_ticks == StallThresholdTicks && progress.stalls == 1);
    progress.checkpoint();
    assert(!progress.stalled && progress.recoveries == 1 && progress.elapsed_ticks == 0);
    progress.checkpoint();
    assert(progress.recoveries == 1);
    for (uint32_t round = 0; round < 100; ++round) {
        for (uint32_t i = 0; i < 10; ++i) progress.on_reference_tick();
        progress.checkpoint();
    }
    assert(progress.stalls == 1 && progress.recoveries == 1);
    for (uint32_t i = 0; i < StallThresholdTicks; ++i) progress.on_reference_tick();
    assert(progress.stalled && progress.stalls == 2);
    progress.checkpoint();
    assert(progress.recoveries == 2);
    progress.stalls = UINT64_MAX;
    progress.recoveries = UINT64_MAX;
    for (uint32_t i = 0; i < StallThresholdTicks; ++i) progress.on_reference_tick();
    assert(progress.stalled && progress.stalls == UINT64_MAX);
    progress.checkpoint();
    assert(!progress.stalled && progress.recoveries == UINT64_MAX);
    std::puts("PASS: watchdog arming, exact threshold, single stall accounting, recovery, continuous heartbeat and saturation");
}
