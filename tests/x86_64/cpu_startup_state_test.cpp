#include "../../kernel/platform/cpu_runtime_table.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::CpuRuntime;

int main() {
    YuanxiangOS::Boot::ACPI::InterruptTopology topology{};
    topology.cpu_count = 4;
    topology.enabled_cpu_count = 4;
    for (uint32_t i = 0; i < 4; ++i) {
        topology.cpus[i].apic_id = i * 2;
        topology.cpus[i].enabled = true;
    }
    Table table;
    assert(!table.begin_startup(1, 2));
    assert(table.initialize(0, &topology));
    assert(table.count() == 4);
    assert(table.online_count() == 1 && table.started_count() == 1);
    assert(table.parked_count() == 0 && table.startup_uncertain_count() == 0);
    assert(!table.begin_startup(0, 0));
    assert(!table.begin_startup(4, 8));
    assert(!table.begin_startup(1, 4));
    assert(!table.confirm_parked(1, 2));
    assert(!table.mark_startup_uncertain(1, 2));
    assert(table.begin_startup(1, 2));
    assert(table.get(1)->state == State::StartupPending);
    assert(!table.begin_startup(1, 2));
    assert(table.started_count() == 1);
    assert(table.confirm_parked(1, 2));
    assert(table.get(1)->state == State::Parked);
    assert(table.parked_count() == 1 && table.started_count() == 2);
    assert(table.online_count() == 1);
    assert(!table.begin_startup(1, 2));
    assert(!table.mark_startup_uncertain(1, 2));
    assert(table.begin_startup(2, 4));
    assert(table.mark_startup_uncertain(2, 4));
    assert(table.get(2)->state == State::StartupUncertain);
    assert(!table.confirm_parked(2, 4));
    assert(!table.begin_startup(2, 4));
    assert(table.startup_uncertain_count() == 1);
    assert(table.parked_count() == 1 && table.started_count() == 2);
    assert(table.online_count() == 1);
    assert(table.get(3)->state == State::Discovered);
    std::puts("[PASS] CPU startup state transitions, terminal failure retention and scheduler-online separation");
}
