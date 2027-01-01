#include "../../kernel/platform/cpu_runtime_table.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::CpuRuntime;
using YuanxiangOS::Boot::ACPI::InterruptTopology;

int main() {
    {
        Table table;
        assert(!table.initialized());
        assert(table.count() == 0 && table.online_count() == 0);
        assert(table.initialize(7, nullptr));
        assert(table.count() == 1 && table.online_count() == 1);
        assert(table.get(0)->apic_id == 7);
        assert(table.get(0)->state == State::BootstrapOnline);
        assert(!table.get(1));
        assert(!table.initialize(8, nullptr));
        assert(table.find_apic_id(8) == InvalidCpuIndex);
    }
    std::puts("[PASS] BSP-only fallback and immutable initialization");
    {
        InterruptTopology topology{};
        topology.cpu_count = 4;
        topology.enabled_cpu_count = 3;
        topology.cpus[0] = {10, 42, true, false, false};
        topology.cpus[1] = {11, 99, false, true, false};
        topology.cpus[2] = {12, 300, true, false, true};
        topology.cpus[3] = {13, 9, true, false, false};
        Table table;
        assert(table.initialize(300, &topology));
        assert(table.count() == 3 && table.online_count() == 1);
        assert(table.get(0)->apic_id == 300);
        assert(table.get(1)->apic_id == 42);
        assert(table.get(2)->apic_id == 9);
        assert(table.get(1)->logical_id == 1);
        assert(table.get(1)->state == State::Discovered);
        assert(table.find_apic_id(99) == InvalidCpuIndex);
        assert(table.find_apic_id(300) == 0);
        assert(table.find_apic_id(42) == 1);
    }
    std::puts("[PASS] BSP-first ordering, sparse/full APIC IDs and disabled CPU exclusion");
    {
        InterruptTopology topology{};
        topology.cpu_count = 16;
        topology.enabled_cpu_count = 16;
        for (uint32_t i = 0; i < 16; ++i) {
            topology.cpus[i] = {i, 100 + i, true, false, false};
        }
        Table table;
        assert(table.initialize(115, &topology));
        assert(table.count() == MaxRuntimeCpus);
        assert(table.online_count() == 1);
        assert(table.excluded_count() == 8);
        assert(table.get(0)->apic_id == 115);
        assert(!table.get(MaxRuntimeCpus));
    }
    std::puts("[PASS] Bounded runtime CPU capacity with BSP retention");
    {
        InterruptTopology topology{};
        topology.cpu_count = 2;
        topology.enabled_cpu_count = 2;
        topology.cpus[0] = {0, 4, true, false, false};
        topology.cpus[1] = {1, 8, true, false, false};
        Table table;
        assert(!table.initialize(3, &topology));
        topology.cpus[1].apic_id = 4;
        assert(!table.initialize(4, &topology));
        topology.cpus[1].apic_id = 8;
        topology.enabled_cpu_count = 1;
        assert(!table.initialize(4, &topology));
        topology.cpu_count = YuanxiangOS::Boot::ACPI::MaxLocalControllers + 1;
        assert(!table.initialize(4, &topology));
        topology.cpu_count = 0;
        assert(!table.initialize(4, &topology));
        assert(!table.initialized() && table.count() == 0);
        topology.cpu_count = 2;
        topology.enabled_cpu_count = 2;
        assert(table.initialize(4, &topology));
    }
    std::puts("[PASS] Invalid topology rejection and transactional initialization");
    return 0;
}
