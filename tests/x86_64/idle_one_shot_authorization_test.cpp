#include "../../kernel/runtime/idle_one_shot_authorization.h"
#include <cassert>
#include <cstdio>
#include <string>

using YuanxiangOS::Runtime::idle_one_shot_authorized;

int main() {
    const std::string base="yuanxiangos.idle_one_shot=1 yuanxiangos.irq=apic yuanxiangos.clocksource=hpet yuanxiangos.clockevent=calibrate yuanxiangos.runtime_probe=1";
    assert(idle_one_shot_authorized(base.c_str()));
    assert(idle_one_shot_authorized((base+" yuanxiangos.mode=headless").c_str()));
    assert(idle_one_shot_authorized(("\t"+base+"\r\n").c_str()));
    assert(!idle_one_shot_authorized(nullptr));
    assert(!idle_one_shot_authorized(""));
    const char* required[]={"yuanxiangos.idle_one_shot=1","yuanxiangos.irq=apic","yuanxiangos.clocksource=hpet","yuanxiangos.clockevent=calibrate","yuanxiangos.runtime_probe=1"};
    for (const auto* token:required) {
        std::string missing=base;
        missing.erase(missing.find(token),std::string(token).size());
        assert(!idle_one_shot_authorized(missing.c_str()));
        assert(!idle_one_shot_authorized((base+" "+token).c_str()));
    }
    std::puts("[PASS] Exact authorization, missing and duplicate tokens");
    const char* invalid[]={"yuanxiangos.idle_one_shot=0","yuanxiangos.idle_one_shot=","yuanxiangos.idle_one_shot_extra=1","yuanxiangos.irq=pic","yuanxiangos.clocksource=pit","yuanxiangos.clockevent=lapic","yuanxiangos.runtime_probe=0","yuanxiangos.smp_sync=1","yuanxiangos.block_write=1","yuanxiangos.watchdogfault=1","yuanxiangos.netirq=msix","yuanxiangos.clockfault=stall","yuanxiangos.ap_startup=1","yuanxiangos.pcifault=1","yuanxiangos.storage_removal=1","yuanxiangos.persistent_probe=1","yuanxiangos.netstopfault=1"};
    for (const auto* token:invalid)
        assert(!idle_one_shot_authorized((base+" "+token).c_str()));
    std::string malformed=base;
    malformed.replace(malformed.find("yuanxiangos.runtime_probe=1"),std::string("yuanxiangos.runtime_probe=1").size(),"yuanxiangos.runtimee=1");
    assert(!idle_one_shot_authorized(malformed.c_str()));
    std::puts("[PASS] Malformed and conflicting authorization rejected");
    std::puts("[PASS] Idle one-shot authorization acceptance 2/2");
    return 0;
}
