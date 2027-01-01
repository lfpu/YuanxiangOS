#ifndef YUANXIANGOS_RUNTIME_IDLE_ONE_SHOT_AUTHORIZATION_H
#define YUANXIANGOS_RUNTIME_IDLE_ONE_SHOT_AUTHORIZATION_H

#include "../platform/clock_event_mode.h"

namespace YuanxiangOS::Runtime {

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

        if (idle_token_prefix(begin,line,"yuanxiangos.idle_one_shot")) {
            if (!E::event_token_equals(begin,line,"yuanxiangos.idle_one_shot=1") || ++idle!=1) return false;
        } else if (idle_token_prefix(begin,line,"yuanxiangos.irq")) {
            if (!E::event_token_equals(begin,line,"yuanxiangos.irq=apic") || ++irq!=1) return false;
        } else if (idle_token_prefix(begin,line,"yuanxiangos.clocksource")) {
            if (!E::event_token_equals(begin,line,"yuanxiangos.clocksource=hpet") || ++source!=1) return false;
        } else if (idle_token_prefix(begin,line,"yuanxiangos.clockevent")) {
            if (!E::event_token_equals(begin,line,"yuanxiangos.clockevent=calibrate") || ++event!=1) return false;
        } else if (idle_token_prefix(begin,line,"yuanxiangos.runtime_probe")) {
            if (!E::event_token_equals(begin,line,"yuanxiangos.runtime_probe=1") || ++runtime!=1) return false;
        } else if (idle_token_prefix(begin,line,"yuanxiangos.block_") || idle_token_prefix(begin,line,"yuanxiangos.ap_") ||
                   idle_token_prefix(begin,line,"yuanxiangos.smp_") || idle_token_prefix(begin,line,"yuanxiangos.clockfault") ||
                   idle_token_prefix(begin,line,"yuanxiangos.watchdogfault") || idle_token_prefix(begin,line,"yuanxiangos.pcifault") ||
                   idle_token_prefix(begin,line,"yuanxiangos.storage_removal") || idle_token_prefix(begin,line,"yuanxiangos.persistent_probe") ||
                   idle_token_prefix(begin,line,"yuanxiangos.netirq") || idle_token_prefix(begin,line,"yuanxiangos.netstopfault")) return false;
    }
    return idle==1 && irq==1 && source==1 && event==1 && runtime==1;
}

static_assert(!idle_one_shot_authorized(nullptr));
static_assert(!idle_one_shot_authorized("yuanxiangos.idle_one_shot=1"));
static_assert(idle_one_shot_authorized("yuanxiangos.idle_one_shot=1 yuanxiangos.irq=apic yuanxiangos.clocksource=hpet yuanxiangos.clockevent=calibrate yuanxiangos.runtime_probe=1"));
static_assert(!idle_one_shot_authorized("yuanxiangos.idle_one_shot=1 yuanxiangos.irq=apic yuanxiangos.clocksource=hpet yuanxiangos.clockevent=calibrate yuanxiangos.runtime_probe=1 yuanxiangos.idle_one_shot=1"));
static_assert(!idle_one_shot_authorized("yuanxiangos.idle_one_shot=1 yuanxiangos.irq=apic yuanxiangos.clocksource=hpet yuanxiangos.clockevent=calibrate yuanxiangos.runtime_probe=1 yuanxiangos.block_write=1"));

}
#endif
