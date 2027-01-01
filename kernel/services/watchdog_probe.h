#ifndef YUANXIANGOS_WATCHDOG_PROBE_H
#define YUANXIANGOS_WATCHDOG_PROBE_H

#if defined(YUANXIANGOS_WATCHDOG_FAULT_FIXTURE)
#include "watchdog_service.h"
#include "serial_management_policy.h"
#include "../boot/boot_info.h"
#include "../platform/clock.h"
#include "../platform/irq.h"
#include "../platform/clock_event.h"
#include "../platform/clock_source.h"
#include "../port.h"

namespace YuanxiangOS::Services::Watchdog {
namespace Fixture {

inline void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

// This isolated fixture deliberately withholds main-context checkpoints.
// The real IRQ0 handler must drive every reference event. Never synthesize
// timer interrupts, directly edit counters, disable IRQs or reset hardware.
inline bool requested() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2)) || !info->cmdline) return false;
    const char* cursor = reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline));
    bool seen = false;
    while (*cursor) {
        while (SerialPolicy::whitespace(*cursor)) ++cursor;
        const char* begin = cursor;
        while (*cursor && !SerialPolicy::whitespace(*cursor)) ++cursor;
        if (!SerialPolicy::prefix(begin, cursor, "yuanxiangos.watchdogfault")) continue;
        if (seen || !SerialPolicy::equals(begin, cursor, "yuanxiangos.watchdogfault=stall")) return false;
        seen = true;
    }
    return seen;
}

inline bool run() {
    if (!Platform::Clock::ready() ||
        !Platform::IrqController::enabled(Platform::IrqController::Timer) ||
        Platform::ClockEvent::backend() != Platform::ClockEvent::Backend::Pit) return false;
    checkpoint();
    const auto initial = snapshot();
    if (!initial.armed || initial.stalled || initial.stalls == UINT64_MAX ||
        initial.recoveries == UINT64_MAX) return false;
    log("[WATCHDOG-FAULT] WITHHOLD MAIN CONTEXT CHECKPOINT\r\n");
    const uint64_t start = Platform::Clock::ticks64();
    bool detected = false;
    // Bounded busy polling also terminates if the PIT itself stops.
    for (uint64_t spin = 0; spin < 1000000000ULL; ++spin) {
        const auto state = snapshot();
        if (state.stalled) {
            detected = state.elapsed_ticks == StallThresholdTicks &&
                       state.stalls == initial.stalls + 1 &&
                       state.recoveries == initial.recoveries &&
                       Platform::Clock::ticks64() - start >= StallThresholdTicks - 1;
            break;
        }
        asm volatile("pause" ::: "memory");
    }
    bool valid = detected && status().state == ServiceState::Failed;
    if (valid) log("[WATCHDOG-FAULT] REAL PIT STALL DETECTED\r\n");
    const uint64_t stalled_at = Platform::Clock::ticks64();
    for (uint64_t spin = 0; valid && spin < 100000000ULL; ++spin) {
        if (Platform::Clock::ticks64() - stalled_at >= 20) break;
        asm volatile("pause" ::: "memory");
    }
    const auto stalled = snapshot();
    valid = valid && Platform::Clock::ticks64() - stalled_at >= 20 &&
            stalled.stalled && stalled.stalls == initial.stalls + 1;
    checkpoint();
    const auto recovered = snapshot();
    valid = valid && !recovered.stalled && recovered.stalls == initial.stalls + 1 &&
            recovered.recoveries == initial.recoveries + 1 &&
            status().state == ServiceState::Running;
    return valid;
}

}
}
#endif
#endif
