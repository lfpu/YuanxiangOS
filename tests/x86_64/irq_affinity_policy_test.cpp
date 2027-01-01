#include "../../kernel/platform/irq_affinity_policy.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform;

static void reject(const CpuRuntime::Table& table,uint32_t logical,
                   uint32_t bsp,uint32_t probe,uint32_t executing) {
    uint32_t destination=0;
    assert(!IrqAffinity::resolve_bsp(table,logical,bsp,probe,executing,destination));
    assert(destination==UINT32_MAX);
}

static void accept(const CpuRuntime::Table& table,uint32_t bsp) {
    uint32_t destination=UINT32_MAX;
    assert(IrqAffinity::resolve_bsp(table,0,bsp,bsp,bsp,destination));
    assert(destination==bsp);
}

int main() {
    CpuRuntime::Table empty;
    reject(empty,0,0,0,0);
    CpuRuntime::Table single;
    assert(single.initialize(7,nullptr));
    accept(single,7);
    reject(single,0,7,7,8);
    reject(single,0,7,8,7);
    reject(single,0,8,8,8);
    reject(single,1,7,7,7);
    reject(single,UINT32_MAX,7,7,7);
    std::puts("[PASS] BSP identity agreement and invalid target rejection");

    YuanxiangOS::Boot::ACPI::InterruptTopology topology{};
    topology.cpu_count=4;
    topology.enabled_cpu_count=4;
    topology.cpus[0].apic_id=19;
    topology.cpus[1].apic_id=7;
    topology.cpus[2].apic_id=31;
    topology.cpus[3].apic_id=47;
    for (uint32_t i=0;i<4;++i) topology.cpus[i].enabled=true;
    CpuRuntime::Table multi;
    assert(multi.initialize(7,&topology));
    accept(multi,7);
    reject(multi,1,7,7,7);
    assert(multi.begin_startup(1,19));
    reject(multi,1,7,7,7);
    assert(multi.confirm_parked(1,19));
    reject(multi,1,7,7,7);
    reject(multi,0,7,7,19);
    assert(multi.begin_startup(2,31));
    assert(multi.mark_startup_uncertain(2,31));
    reject(multi,2,7,7,7);
    reject(multi,3,47,47,47);
    accept(multi,7);
    std::puts("[PASS] Discovered, pending, parked and uncertain APs remain unauthorized");

    CpuRuntime::Table highest;
    assert(highest.initialize(254,nullptr));
    accept(highest,254);
    CpuRuntime::Table broadcast;
    assert(broadcast.initialize(255,nullptr));
    reject(broadcast,0,255,255,255);
    CpuRuntime::Table extended;
    assert(extended.initialize(256,nullptr));
    reject(extended,0,256,256,256);
    reject(single,0,7,7,UINT32_MAX);
    std::puts("[PASS] Physical xAPIC destination bounds and invalid read rejection");
    std::puts("[PASS] IRQ affinity policy acceptance 3/3");
    return 0;
}
