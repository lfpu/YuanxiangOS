#ifndef GRAPHOS_RUNTIME_IDLE_ONE_SHOT_AUTHORIZATION_H
#define GRAPHOS_RUNTIME_IDLE_ONE_SHOT_AUTHORIZATION_H

#include "../platform/clock_event_mode.h"

namespace GraphOS::Runtime {

constexpr bool idle_token_prefix(const char* begin,const char* end,const char* name) noexcept {
    while (begin!=end && *name && *begin==*name) {
        ++begin;
        ++name;
    }
    return !*name;
}

constexpr bool idle_one_shot_authorized(const char* line) noexcept {
    if (!line) return false;
    namespace E=Platform::ClockEvent;
    unsigned idle=0,irq=0,source=0,event=0,runtime=0;
    while (*line) {
        while (E::event_whitespace(*line)) ++line;
        if (!*line) break;
        const char* begin=line;
        while (*line && !E::event_whitespace(*line)) ++line;

        if (idle_token_prefix(begin,line,"graphos.idle_one_shot")) {
            if (!E::event_token_equals(begin,line,"graphos.idle_one_shot=1") || ++idle!=1) return false;
        } else if (idle_token_prefix(begin,line,"graphos.irq")) {
            if (!E::event_token_equals(begin,line,"graphos.irq=apic") || ++irq!=1) return false;
        } else if (idle_token_prefix(begin,line,"graphos.clocksource")) {
            if (!E::event_token_equals(begin,line,"graphos.clocksource=hpet") || ++source!=1) return false;
        } else if (idle_token_prefix(begin,line,"graphos.clockevent")) {
            if (!E::event_token_equals(begin,line,"graphos.clockevent=calibrate") || ++event!=1) return false;
        } else if (idle_token_prefix(begin,line,"graphos.runtime_probe")) {
            if (!E::event_token_equals(begin,line,"graphos.runtime_probe=1") || ++runtime!=1) return false;
        } else if (idle_token_prefix(begin,line,"graphos.block_") || idle_token_prefix(begin,line,"graphos.ap_") ||
                   idle_token_prefix(begin,line,"graphos.smp_") || idle_token_prefix(begin,line,"graphos.clockfault") ||
                   idle_token_prefix(begin,line,"graphos.watchdogfault") || idle_token_prefix(begin,line,"graphos.pcifault") ||
                   idle_token_prefix(begin,line,"graphos.storage_removal") || idle_token_prefix(begin,line,"graphos.persistent_probe") ||
                   idle_token_prefix(begin,line,"graphos.netirq") || idle_token_prefix(begin,line,"graphos.netstopfault")) return false;
    }
    return idle==1 && irq==1 && source==1 && event==1 && runtime==1;
}

static_assert(!idle_one_shot_authorized(nullptr));
static_assert(!idle_one_shot_authorized("graphos.idle_one_shot=1"));
static_assert(idle_one_shot_authorized("graphos.idle_one_shot=1 graphos.irq=apic graphos.clocksource=hpet graphos.clockevent=calibrate graphos.runtime_probe=1"));
static_assert(!idle_one_shot_authorized("graphos.idle_one_shot=1 graphos.irq=apic graphos.clocksource=hpet graphos.clockevent=calibrate graphos.runtime_probe=1 graphos.idle_one_shot=1"));
static_assert(!idle_one_shot_authorized("graphos.idle_one_shot=1 graphos.irq=apic graphos.clocksource=hpet graphos.clockevent=calibrate graphos.runtime_probe=1 graphos.block_write=1"));

}
#endif
