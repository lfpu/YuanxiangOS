#ifndef YUANXIANGOS_RUNTIME_IDLE_ONE_SHOT_FIXTURE_H
#define YUANXIANGOS_RUNTIME_IDLE_ONE_SHOT_FIXTURE_H

#include "idle_one_shot_authorization.h"
#include "idle_one_shot_policy.h"
#include "../platform/apic_timer.h"
#include "../platform/apic_irq.h"
#include "../platform/apic_timer_encoding.h"
#include "../platform/clock_event.h"
#include "../platform/clock_source.h"

namespace YuanxiangOS::Runtime {

// Experimental BSP-only idle event. All arm/finish operations require
// local IRQ exclusion. PIT retains scheduler and reference ownership.
class IdleOneShotFixture {
public:
    bool authorized=false;
    bool disabled=false;
    uint64_t armed=0;
    uint64_t delivered=0;
    uint64_t interrupted=0;
    uint64_t rejected=0;
    uint64_t invalid=0;
    uint64_t periodic=0;

    bool initialize(const char* command_line) noexcept {
        authorized=idle_one_shot_authorized(command_line) && reference_ready();
        return authorized;
    }

    bool arm(WakeDeadline::Plan plan,uint64_t sampled_ns) noexcept {
        if (!authorized || disabled) return fallback();
        if (active_ || !reference_ready()) {
            disabled=true;
            ++invalid;
            return fallback();
        }
        const uint64_t now=Platform::ClockSource::nanoseconds();
        if (sampled_ns==UINT64_MAX || now==UINT64_MAX || now<sampled_ns || !reference_ready()) {
            disabled=true;
            ++invalid;
            return fallback();
        }
        // Charge elapsed plan collection time and reserve programming margin.
        const uint64_t elapsed=now-sampled_ns;
        constexpr uint64_t ProgrammingMarginNs=100000ULL;
        if (elapsed>=plan.delay_ns || plan.delay_ns-elapsed<=ProgrammingMarginNs)
            return fallback();
        plan.delay_ns-=elapsed+ProgrammingMarginNs;
        const auto* calibration=Platform::ApicTimer::info();
        const auto delay=idle_one_shot_delay({authorized,calibration!=nullptr,true,true,plan});
        if (!delay) return fallback();
        const auto count=Platform::ApicTimerEncoding::one_shot_count(
            calibration->calibration_elapsed_counts,calibration->calibration_elapsed_ns,delay);
        before_=Platform::ApicIrq::one_shot_delivered();
        if (!count || before_==UINT64_MAX || !Platform::ApicIrq::start_timer_one_shot(calibration->calibration_divisor,count)) {
            ++rejected;
            return fallback();
        }
        active_=true;
        ++armed;
        return true;
    }

    void finish() noexcept {
        if (!active_) {
            ++invalid;
            disabled=true;
            return;
        }
        const auto after=Platform::ApicIrq::one_shot_delivered();
        const bool stopped=Platform::ApicIrq::stop_timer_one_shot();
        active_=false;
        const auto result=classify_idle_wake(before_,after,stopped);
        if (result==IdleWakeResult::Delivered) ++delivered;
        else if (result==IdleWakeResult::Interrupted) ++interrupted;
        else {
            ++invalid;
            disabled=true;
        }
        // The hardware stop routine already fails closed if it cannot
        // verify masked/stopped state. Never rearm after ownership loss.
        if (!reference_ready()) disabled=true;
    }

private:
    bool active_=false;
    uint64_t before_=0;

    bool fallback() noexcept {
        ++periodic;
        return false;
    }

    static bool reference_ready() noexcept {
        return Platform::ApicTimer::status()==Platform::ApicTimer::Status::Calibrated &&
            Platform::ApicTimer::info()!=nullptr &&
            Platform::ClockSource::backend()==Platform::ClockSource::Backend::Hpet &&
            Platform::ClockEvent::backend()==Platform::ClockEvent::Backend::Pit &&
            Platform::ApicIrq::timer_owned() && Platform::ApicIrq::enabled(0);
    }
};

}
#endif
