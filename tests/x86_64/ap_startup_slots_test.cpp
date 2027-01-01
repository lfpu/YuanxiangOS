#include "../../kernel/platform/ap_startup_slots.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using namespace YuanxiangOS::Platform;
using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    static_assert(!std::is_copy_constructible<StartupSlots>::value);
    static_assert(!std::is_move_constructible<StartupSlots>::value);
    for (uint32_t count = 1; count <= 8; ++count) {
        YuanxiangOS::Boot::ACPI::InterruptTopology topology{};
        topology.cpu_count = count;
        topology.enabled_cpu_count = count;
        for (uint32_t i = 0; i < count; ++i) {
            topology.cpus[i].apic_id = 3 + i * 4;
            topology.cpus[i].enabled = true;
        }
        CpuRuntime::Table table;
        StartupSlots slots;
        assert(!slots.initialize(table));
        assert(table.initialize(3, &topology));
        assert(slots.initialize(table));
        assert(!slots.initialize(table));
        assert(slots.count() == count - 1);
        assert(!slots.get(0) && !slots.get(count));
        assert(slots.count_state(SlotState::Planned) == count - 1);
        assert(!slots.publish(0, 3));
        for (uint32_t id = 1; id < count; ++id) {
            const auto* slot = slots.get(id);
            assert(slot && slot->logical_id == id);
            assert(slot->apic_id == 3 + id * 4);
            assert(slot->address == 0x70000u + (id - 1) * 4096u);
            assert(slot->vector == 0x70u + id - 1u);
            assert(!slots.confirm_parked(id, slot->apic_id));
            assert(!slots.publish(id, slot->apic_id + 1));
            assert(slots.publish(id, slot->apic_id));
            assert(!slots.publish(id, slot->apic_id));
            if (id & 1u) {
                assert(slots.confirm_parked(id, slot->apic_id));
                assert(slot->state == SlotState::Parked);
                assert(!slots.mark_uncertain(id, slot->apic_id));
            } else {
                assert(slots.mark_uncertain(id, slot->apic_id));
                assert(slot->state == SlotState::Uncertain);
                assert(!slots.confirm_parked(id, slot->apic_id));
            }
            assert(!slots.publish(id, slot->apic_id));
            for (uint32_t other = 1; other < id; ++other) {
                assert(slots.get(other)->address + SlotBytes <= slot->address);
                assert(slots.get(other)->vector != slot->vector);
            }
        }
        assert(slots.count_state(SlotState::Parked) == count / 2);
        assert(slots.count_state(SlotState::Uncertain) == (count - 1) / 2);
        assert(table.online_count() == 1);
        assert(table.parked_count() == 0);
    }
    YuanxiangOS::Boot::ACPI::InterruptTopology topology{};
    topology.cpu_count = topology.enabled_cpu_count = 2;
    topology.cpus[0].enabled = topology.cpus[1].enabled = true;
    topology.cpus[0].apic_id = 0;
    topology.cpus[1].apic_id = 255;
    CpuRuntime::Table invalid;
    assert(invalid.initialize(0, &topology));
    StartupSlots rejected;
    assert(!rejected.initialize(invalid));
    assert(!rejected.initialized() && rejected.count() == 0);
    std::puts("[PASS] Independent AP startup slots for 1-8 CPUs, unique SIPI vectors, irreversible publication and invalid destination rejection");
}
