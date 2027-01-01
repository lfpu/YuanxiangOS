#include "watchdog_service.h"
#include "../arch/x86/interrupt_state.h"
#include "../platform/clock.h"
#include "../platform/irq.h"

namespace YuanxiangOS::Services::Watchdog {
namespace {
Progress progress{};
}

void checkpoint() {
    const auto flags = X86::save_and_disable_interrupts();
    progress.checkpoint();
    X86::restore_interrupts(flags);
}

void on_pit_interrupt() {
    // Called only from the acknowledged PIT IRQ path on the single BSP.
    // No allocation, logging, reset, or additional hardware access in ISR.
    progress.on_reference_tick();
}

Progress snapshot() {
    const auto flags = X86::save_and_disable_interrupts();
    const Progress result = progress;
    X86::restore_interrupts(flags);
    return result;
}

void poll() {
    // Runtime heartbeat is published by the explicit main-loop checkpoint.
}

ServiceStatus status() {
    const auto info = snapshot();
    if (!Platform::Clock::ready() || !Platform::IrqController::enabled(Platform::IrqController::Timer))
        return {ServiceState::Failed, true, true, 0, 1};
    if (!info.armed || !info.observed_tick)
        return {ServiceState::Starting, true, true, 0, 0};
    if (info.stalled)
        return {ServiceState::Failed, true, true, 0, 2};
    return {ServiceState::Running, true, true, 0, 0};
}

bool request_enabled(bool) { return false; }

}
