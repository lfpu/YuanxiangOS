#ifndef YUANXIANGOS_PLATFORM_APIC_TIMER_H
#define YUANXIANGOS_PLATFORM_APIC_TIMER_H
#include <stdint.h>

namespace YuanxiangOS::Platform::ApicTimer {

enum class Status : uint8_t {
    Uninitialized,
    ControllerUnavailable,
    UnsafeState,
    Ready,
    CalibrationFailed,
    Calibrated,
Active
};

struct Info {
    uint32_t original_lvt;
    uint32_t original_divide;
    uint32_t original_initial_count;
    uint32_t original_current_count;
    uint32_t calibration_divisor;
    uint32_t periodic_initial_count;
    uint64_t calibration_elapsed_ns;
    uint64_t calibration_elapsed_counts;
};

// Requires the active xAPIC controller owned by ApicIrq.
// Discovery does not modify hardware state.
bool initialize();
Status status();
// Called from the acknowledged PIT interrupt path on the single BSP.
void on_pit_watchdog();
#if defined(YUANXIANGOS_CLOCK_EVENT_FAULT_FIXTURE)
void fault_test_run();
#endif
const Info* info();

}
#endif
