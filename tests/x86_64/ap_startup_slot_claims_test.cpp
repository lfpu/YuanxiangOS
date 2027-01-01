#include "../../kernel/platform/ap_startup_slot_claims.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using namespace YuanxiangOS::Platform;
using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    static_assert(!std::is_copy_constructible<StartupSlotClaims>::value);
    static_assert(!std::is_move_constructible<StartupSlotClaims>::value);
    MultibootMemoryMapEntry map[] = {{20, 0, 0x9f000, 1}};
    MemoryView view{reinterpret_cast<const uint8_t*>(map), sizeof(map), nullptr, 0, 0x9f000, 0x9e000};
    for (uint32_t count = 1; count <= 8; ++count) {
        YuanxiangOS::Boot::ACPI::InterruptTopology topology{};
        topology.cpu_count = topology.enabled_cpu_count = count;
        for (uint32_t i = 0; i < count; ++i) {
            topology.cpus[i].apic_id = 3 + i * 4;
            topology.cpus[i].enabled = true;
        }
        CpuRuntime::Table table;
        StartupSlotClaims claims;
        assert(!claims.initialize(table));
        assert(table.initialize(3, &topology));
        assert(claims.initialize(table));
        assert(!claims.initialize(table));
        assert(claims.count() == count - 1);
        assert(!claims.get(0) && !claims.get(count));
        assert(!claims.acquire(0, 3, SlotBase, view, true));
        for (uint32_t id = 1; id < count; ++id) {
            const auto* slot = claims.slot(id);
            const uint32_t address = slot->address;
            const uint32_t apic = slot->apic_id;
            assert(!claims.publish(id, apic));
            assert(!claims.acquire(id, apic, address, view, false));
            assert(!claims.acquire(id, apic + 1, address, view, true));
            assert(!claims.acquire(id, apic, address + 1, view, true));
            for (uint32_t other = 1; other < count; ++other) {
                if (other == id) continue;
                assert(!claims.acquire(id, apic, claims.slot(other)->address, view, true));
            }
            assert(claims.acquire(id, apic, address, view, true));
            assert(!claims.acquire(id, apic, address, view, true));
            assert(!claims.release_unpublished(id, apic + 1, true));
            assert(claims.get(id)->state() == ClaimState::Claimed);
        }
        for (uint32_t id = 1; id < count; ++id)
            assert(claims.get(id)->state() == ClaimState::Claimed);
        for (uint32_t id = 1; id < count; ++id) {
            const auto* slot = claims.slot(id);
            const uint32_t address = slot->address;
            const uint32_t apic = slot->apic_id;
            if (id % 3 == 0) {
                assert(!claims.release_unpublished(id, apic, false));
                assert(claims.get(id)->state() == ClaimState::Quarantined);
                assert(!claims.release_unpublished(id, apic, true));
                assert(!claims.publish(id, apic));
            } else {
                assert(claims.release_unpublished(id, apic, true));
                assert(claims.get(id)->state() == ClaimState::Empty);
                assert(!claims.release_unpublished(id, apic, true));
                assert(claims.acquire(id, apic, address, view, true));
                assert(!claims.publish(id, apic + 1));
                assert(claims.publish(id, apic));
                assert(!claims.publish(id, apic));
                assert(!claims.release_unpublished(id, apic, true));
                if (id % 3 == 1) {
                    assert(claims.confirm_parked(id, apic));
                    assert(!claims.mark_uncertain(id, apic));
                    assert(slot->state == SlotState::Parked);
                } else {
                    assert(claims.mark_uncertain(id, apic));
                    assert(!claims.confirm_parked(id, apic));
                    assert(slot->state == SlotState::Uncertain);
                }
                assert(claims.get(id)->state() == ClaimState::Published);
            }
            assert(claims.get(id)->address() == address);
            assert(claims.get(id)->vector() == slot->vector);
            assert(!claims.acquire(id, apic, address, view, true));
            for (uint32_t other = id + 1; other < count; ++other)
                assert(claims.get(other)->state() == ClaimState::Claimed);
        }
        assert(table.online_count() == 1);
        assert(table.parked_count() == 0);
    }
    std::puts("[PASS] Independent claim registry: 1-8 CPUs, cross-slot rejection, unpublished rollback, irreversible quarantine, publication and uncertain delivery retention");
}
