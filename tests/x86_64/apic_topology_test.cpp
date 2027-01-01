#include "../../kernel/platform/apic_topology.h"
#include <assert.h>

using namespace YuanxiangOS::Platform;
using YuanxiangOS::Boot::ACPI::InterruptTopology;

int main() {
    InterruptTopology topology{};
    topology.local_apic_address = 0xfee00000;
    topology.io_controller_count = 2;
    topology.io_controllers[0] = {2, 0xfec00000, 0};
    topology.io_controllers[1] = {3, 0xfec01000, 24};
    topology.override_count = 2;
    topology.overrides[0] = {0, 2, 0};
    topology.overrides[1] = {9, 27, 15};
    IoApicRange ranges[2] = {{2, 0xfec00000, 0, 24, 0x20}, {3, 0xfec01000, 24, 24, 0x20}};
    ApicRoute route{};
    assert(validate_ioapic_ranges(ranges, 2));
    assert(resolve_apic_route(topology, ranges, 2, 0, route));
    assert(route.gsi == 2 && route.controller_index == 0 && route.pin == 2 && !route.active_low && !route.level_triggered);
    assert(resolve_apic_route(topology, ranges, 2, 1, route));
    assert(route.gsi == 1 && route.pin == 1);
    assert(resolve_apic_route(topology, ranges, 2, 9, route));
    assert(route.gsi == 27 && route.controller_index == 1 && route.pin == 3 && route.active_low && route.level_triggered);
    assert(!resolve_apic_route(topology, ranges, 2, 16, route));
    assert(!resolve_apic_route(topology, ranges, 1, 9, route));
    assert(!validate_ioapic_ranges(nullptr, 2));
    assert(!validate_ioapic_ranges(ranges, 0));
    const auto original = ranges[1];
    ranges[1].gsi_base = 23;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].id = 2;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].physical_address = ranges[0].physical_address;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].physical_address++;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].redirection_count = 0;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].redirection_count = 121;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].gsi_base = UINT32_MAX - 10;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].version = 0xff;
    assert(!validate_ioapic_ranges(ranges, 2));
    ranges[1] = original; ranges[1].id = 4;
    assert(validate_ioapic_ranges(ranges, 2));
    assert(!resolve_apic_route(topology, ranges, 2, 9, route));
    ranges[1] = original; topology.overrides[1].gsi = 48;
    assert(!resolve_apic_route(topology, ranges, 2, 9, route));
    topology.overrides[1].gsi = 27; topology.overrides[1].flags = 2;
    assert(!resolve_apic_route(topology, ranges, 2, 9, route));
    return 0;
}
