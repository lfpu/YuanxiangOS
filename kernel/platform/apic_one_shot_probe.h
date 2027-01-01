#ifndef YUANXIANGOS_PLATFORM_APIC_ONE_SHOT_PROBE_H
#define YUANXIANGOS_PLATFORM_APIC_ONE_SHOT_PROBE_H

#include "apic_irq.h"
#include "apic_timer.h"
#include "apic_timer_encoding.h"
#include "clock_event.h"
#include "clock_source.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Platform::ApicOneShotProbe {
namespace Encoding=ApicTimerEncoding;

// Use independent PIT delivery and a bounded polling budget. Never depend
// on the timer under test to guarantee termination.
inline bool wait_for(uint64_t start,uint64_t duration,uint64_t expected_events) {
    for (uint32_t attempt=0;attempt<125000u;++attempt) {
        const uint64_t now=ClockSource::nanoseconds();
        if (ClockSource::backend()!=ClockSource::Backend::Hpet ||
            ClockEvent::backend()!=ClockEvent::Backend::Pit ||
            now==UINT64_MAX || now<start ||
            ApicIrq::one_shot_delivered()!=expected_events) return false;
        if (now-start>=duration) return true;
        for (uint32_t spin=0;spin<4096u;++spin)
            asm volatile("pause" ::: "memory");
    }
    return false;
}

inline bool run(const ApicTimer::Info& calibration) {
    if (ClockSource::backend()!=ClockSource::Backend::Hpet ||
        ClockEvent::backend()!=ClockEvent::Backend::Pit ||
        !ApicIrq::timer_owned() || !ApicIrq::enabled(0)) return false;
    const uint32_t divisor=calibration.calibration_divisor;
    const uint32_t count=Encoding::one_shot_count(calibration.calibration_elapsed_counts,
        calibration.calibration_elapsed_ns,20000000ULL);
    if (!count) return false;
    const auto initial_flags=X86::save_and_disable_interrupts();
    const uint64_t pit_start=ApicIrq::delivered(0);
    const uint64_t ticks_start=Clock::ticks64();
    const uint64_t events_start=ApicIrq::one_shot_delivered();
    X86::restore_interrupts(initial_flags);
    if (!(initial_flags&(1u<<9)) || events_start>UINT64_MAX-4u) return false;

    for (uint32_t round=0;round<4;++round) {
        const uint64_t expected=events_start+round+1u;
        const auto flags=X86::save_and_disable_interrupts();
        const uint64_t start=ClockSource::nanoseconds();
        bool armed=ApicIrq::start_timer_one_shot(divisor,count);
        bool duplicate_rejected=armed && !ApicIrq::start_timer_one_shot(divisor,count);
        X86::restore_interrupts(flags);
        if (!armed) return false;
        if (!duplicate_rejected) {
            ApicIrq::stop_timer_one_shot();
            return false;
        }
        bool received=false;
        for (uint32_t attempt=0;attempt<62500u;++attempt) {
            const uint64_t now=ClockSource::nanoseconds();
            const uint64_t events=ApicIrq::one_shot_delivered();
            if (now<start || now==UINT64_MAX || now-start>100000000ULL ||
                ClockSource::backend()!=ClockSource::Backend::Hpet || events>expected) break;
            if (events==expected) {
                received=now-start>=10000000ULL;
                break;
            }
            for (uint32_t spin=0;spin<4096u;++spin)
                asm volatile("pause" ::: "memory");
        }
        // Keep the expired timer armed for another 40 ms. A periodic
        // configuration error must not be accepted as a single-shot event.
        const bool quiet=received && wait_for(ClockSource::nanoseconds(),40000000ULL,expected);
        const bool stopped=ApicIrq::stop_timer_one_shot();
        if (!quiet || !stopped || ApicIrq::stop_timer_one_shot()) return false;
    }

    // Cancel a longer event under IRQ exclusion and verify no subsequent
    // delivery. The PIT remains active throughout the cancellation window.
    const uint32_t cancel_count=Encoding::one_shot_count(calibration.calibration_elapsed_counts,
        calibration.calibration_elapsed_ns,100000000ULL);
    if (!cancel_count) return false;
    const auto cancel_flags=X86::save_and_disable_interrupts();
    const bool armed=ApicIrq::start_timer_one_shot(divisor,cancel_count);
    const bool cancelled=armed && ApicIrq::stop_timer_one_shot();
    X86::restore_interrupts(cancel_flags);
    if (!cancelled || !wait_for(ClockSource::nanoseconds(),150000000ULL,events_start+4u)) return false;

    const auto final_flags=X86::save_and_disable_interrupts();
    const uint64_t pit_delta=ApicIrq::delivered(0)-pit_start;
    const uint64_t ticks_delta=Clock::ticks64()-ticks_start;
    uint32_t lvt=0,initial=0,current=0;
    const bool stopped=ApicIrq::read_timer_register(Encoding::LvtTimer,lvt) &&
        ApicIrq::read_timer_register(Encoding::InitialCount,initial) &&
        ApicIrq::read_timer_register(Encoding::CurrentCount,current) &&
        Encoding::lvt_matches(Encoding::encode_lvt(0x40,true,false),lvt) && !initial && !current;
    const bool valid=stopped && pit_delta>0 && ticks_delta==pit_delta &&
        ClockEvent::backend()==ClockEvent::Backend::Pit && ApicIrq::enabled(0) &&
        ApicIrq::one_shot_delivered()==events_start+4u;
    X86::restore_interrupts(final_flags);
    return valid;
}

}
#endif
