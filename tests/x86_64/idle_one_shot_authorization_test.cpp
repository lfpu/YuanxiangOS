#include "../../kernel/runtime/idle_one_shot_authorization.h"
#include <cassert>
#include <cstdio>
#include <string>

using GraphOS::Runtime::idle_one_shot_authorized;

int main() {
    const std::string base="graphos.idle_one_shot=1 graphos.irq=apic graphos.clocksource=hpet graphos.clockevent=calibrate graphos.runtime_probe=1";
    assert(idle_one_shot_authorized(base.c_str()));
    assert(idle_one_shot_authorized((base+" graphos.mode=headless").c_str()));
    assert(idle_one_shot_authorized(("\t"+base+"\r\n").c_str()));
    assert(!idle_one_shot_authorized(nullptr));
    assert(!idle_one_shot_authorized(""));
    const char* required[]={"graphos.idle_one_shot=1","graphos.irq=apic","graphos.clocksource=hpet","graphos.clockevent=calibrate","graphos.runtime_probe=1"};
    for (const auto* token:required) {
        std::string missing=base;
        missing.erase(missing.find(token),std::string(token).size());
        assert(!idle_one_shot_authorized(missing.c_str()));
        assert(!idle_one_shot_authorized((base+" "+token).c_str()));
    }
    std::puts("[PASS] Exact authorization, missing and duplicate tokens");
    const char* invalid[]={"graphos.idle_one_shot=0","graphos.idle_one_shot=","graphos.idle_one_shot_extra=1","graphos.irq=pic","graphos.clocksource=pit","graphos.clockevent=lapic","graphos.runtime_probe=0","graphos.smp_sync=1","graphos.block_write=1","graphos.watchdogfault=1","graphos.netirq=msix","graphos.clockfault=stall","graphos.ap_startup=1","graphos.pcifault=1","graphos.storage_removal=1","graphos.persistent_probe=1","graphos.netstopfault=1"};
    for (const auto* token:invalid)
        assert(!idle_one_shot_authorized((base+" "+token).c_str()));
    std::string malformed=base;
    malformed.replace(malformed.find("graphos.runtime_probe=1"),std::string("graphos.runtime_probe=1").size(),"graphos.runtimee=1");
    assert(!idle_one_shot_authorized(malformed.c_str()));
    std::puts("[PASS] Malformed and conflicting authorization rejected");
    std::puts("[PASS] Idle one-shot authorization acceptance 2/2");
    return 0;
}
