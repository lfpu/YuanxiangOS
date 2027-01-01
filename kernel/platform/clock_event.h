#ifndef YUANXIANGOS_PLATFORM_CLOCK_EVENT_H
#define YUANXIANGOS_PLATFORM_CLOCK_EVENT_H
#include "clock.h"
#include <stdint.h>

namespace YuanxiangOS::Platform::ClockEvent {

// ClockEvent owns periodic scheduler event selection, independently of
// the interrupt controller and monotonic ClockSource backend.
enum class Backend : uint8_t {
    Pit,
    LocalApic
};

constexpr uint32_t Frequency = Clock::TickHz;
constexpr uint8_t PitVector = 32;
constexpr uint8_t LocalApicVector = 0x40;
static_assert(Frequency == 100, "Preserve the scheduler tick ABI");
static_assert(LocalApicVector >= 48 && LocalApicVector != 128 && LocalApicVector != 255,
              "Local timer vector must not overlap legacy IRQs, syscalls or spurious vector");

// Single-BSP event ownership. The default and i386 backend remain PIT.
// Transitions must be serialized with interrupt delivery by the caller.
#if defined(__x86_64__)
inline Backend selected_backend = Backend::Pit;
inline bool select_backend(Backend requested) {
    if (requested != Backend::Pit && requested != Backend::LocalApic) return false;
    const auto flags = X86::save_and_disable_interrupts();
    selected_backend = requested;
    X86::restore_interrupts(flags);
    return true;
}
inline Backend backend() { return selected_backend; }
#else
inline Backend backend() { return Backend::Pit; }
#endif

inline bool accepts(Backend source) {
    return source == backend();
}

// Return true only when the hardware event contributes a scheduler tick.
// Interrupt acknowledgment remains the responsibility of its controller.
inline bool on_interrupt(Backend source) {
    if (!accepts(source)) return false;
    Clock::on_timer_interrupt();
    return true;
}

}
#endif
