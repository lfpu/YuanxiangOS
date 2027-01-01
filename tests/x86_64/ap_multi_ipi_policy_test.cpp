#include "../../kernel/platform/ap_multi_ipi_policy.h"
#include <cassert>
#include <cstdio>
#include <type_traits>

using namespace YuanxiangOS::Platform;
using namespace YuanxiangOS::Platform::ApStartup;

int main() {
    static_assert(!std::is_copy_constructible<MultiIpi::Policy>::value);
    for (uint32_t count = 1; count <= 8; ++count) {
        YuanxiangOS::Boot::ACPI::InterruptTopology topology{};
        topology.cpu_count = topology.enabled_cpu_count = count;
        for (uint32_t i = 0; i < count; ++i) {
            topology.cpus[i].apic_id = 3 + i * 4;
            topology.cpus[i].enabled = true;
        }
        CpuRuntime::Table table;
        MultiIpi::Policy policy;
        Ipi::Command command{};
        assert(!policy.begin(table, 1, 7, true, Ipi::Kind::Init, command));
        assert(table.initialize(3, &topology));
        assert(!policy.begin(table, 0, 3, true, Ipi::Kind::Init, command));
        assert(!policy.begin(table, count, 255, true, Ipi::Kind::Init, command));
        for (uint32_t id = 1; id < count; ++id) {
            const uint32_t apic = table.get(id)->apic_id;
            assert(!policy.begin(table, id, apic, true, Ipi::Kind::Init, command));
            assert(table.begin_startup(id, apic));
            assert(!policy.begin(table, id, apic, false, Ipi::Kind::Init, command));
            assert(!policy.begin(table, id, 3, true, Ipi::Kind::Init, command));
            assert(!policy.begin(table, id, 255, true, Ipi::Kind::Init, command));
            assert(!policy.begin(table, id, apic + 1, true, Ipi::Kind::Init, command));
            assert(!policy.begin(table, id, apic, true, Ipi::Kind::Sipi, command));
            assert(!policy.begin(table, id, apic, true, static_cast<Ipi::Kind>(255), command));
            assert(command.high == 0 && command.low == 0);
            assert(policy.begin(table, id, apic, true, Ipi::Kind::Init, command));
            assert(command.high == (apic << 24));
            assert(command.low == Ipi::InitAssert);
            assert(policy.phase(id) == MultiIpi::Phase::InitPending);
            assert(!policy.begin(table, id, apic, true, Ipi::Kind::Init, command));
            assert(!policy.begin(table, id, apic, true, Ipi::Kind::Sipi, command));
            assert(!policy.finish(0, true));
            assert(!policy.finish(id == 1 ? 2 : 1, true));
            const bool init_ok = id % 3 != 0;
            assert(policy.finish(id, init_ok));
            assert(!policy.finish(id, true));
            if (!init_ok) {
                assert(policy.phase(id) == MultiIpi::Phase::Failed);
                assert(!policy.begin(table, id, apic, true, Ipi::Kind::Sipi, command));
                assert(table.mark_startup_uncertain(id, apic));
            } else {
                assert(policy.phase(id) == MultiIpi::Phase::InitDelivered);
                assert(!policy.begin(table, id, apic, true, Ipi::Kind::Init, command));
                assert(policy.begin(table, id, apic, true, Ipi::Kind::Sipi, command));
                assert(command.high == (apic << 24));
                assert(command.low == (Ipi::Startup | (0x70u + id - 1)));
                assert(policy.phase(id) == MultiIpi::Phase::SipiPending);
                assert(!policy.begin(table, id, apic, true, Ipi::Kind::Sipi, command));
                const bool sipi_ok = id % 3 == 1;
                assert(policy.finish(id, sipi_ok));
                if (sipi_ok) {
                    assert(policy.phase(id) == MultiIpi::Phase::Complete);
                    assert(table.confirm_parked(id, apic));
                } else {
                    assert(policy.phase(id) == MultiIpi::Phase::Failed);
                    assert(table.mark_startup_uncertain(id, apic));
                }
            }
            assert(!policy.begin(table, id, apic, true, Ipi::Kind::Init, command));
            assert(!policy.begin(table, id, apic, true, Ipi::Kind::Sipi, command));
            assert(table.online_count() == 1);
        }
        assert(table.parked_count() + table.startup_uncertain_count() == count - 1);
    }
    std::puts("[PASS] Multi-AP directed INIT/SIPI policy: 1-8 CPUs, unique vectors, ordered delivery, independent failures and no retries");
}
