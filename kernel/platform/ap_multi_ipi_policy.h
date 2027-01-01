#ifndef YUANXIANGOS_PLATFORM_AP_MULTI_IPI_POLICY_H
#define YUANXIANGOS_PLATFORM_AP_MULTI_IPI_POLICY_H

#include "ap_startup_ipi.h"
#include "ap_startup_slots.h"

namespace YuanxiangOS::Platform::ApStartup::MultiIpi {

// Restricted BSP-owned delivery accounting. Each destination receives at
// most one INIT and one SIPI. A failed delivery cannot be retried.
enum class Phase : uint8_t { Empty, InitPending, InitDelivered, SipiPending, Complete, Failed };

struct Delivery {
    uint32_t apic_id;
    Phase phase;
};

class Policy {
public:
    Policy() = default;
    Policy(const Policy&) = delete;
    Policy& operator=(const Policy&) = delete;

    bool begin(const CpuRuntime::Table& table, uint32_t id,
               uint32_t destination, bool published, Ipi::Kind kind,
               Ipi::Command& command) {
        command = {};
        if (!published || active_id_ || !id || id > SlotCount || table.online_count() != 1)
            return false;
        const auto* bsp = table.get(0);
        const auto* target = table.get(id);
        if (!bsp || !target || bsp->state != CpuRuntime::State::BootstrapOnline ||
            target->state != CpuRuntime::State::StartupPending || target->logical_id != id ||
            target->apic_id != destination || destination >= 255u ||
            bsp->apic_id >= 255u || destination == bsp->apic_id) return false;
        auto& delivery = deliveries_[id - 1];
        const uint32_t vector = (SlotBase / SlotBytes) + id - 1;
        switch (kind) {
            case Ipi::Kind::Init:
                if (delivery.phase != Phase::Empty) return false;
                delivery.apic_id = destination;
                delivery.phase = Phase::InitPending;
                command.low = Ipi::InitAssert;
                break;
            case Ipi::Kind::Sipi:
                if (delivery.phase != Phase::InitDelivered || delivery.apic_id != destination)
                    return false;
                delivery.phase = Phase::SipiPending;
                command.low = Ipi::Startup | vector;
                break;
            default: return false;
        }
        command.high = destination << 24;
        active_id_ = id;
        return true;
    }

    bool finish(uint32_t id, bool delivered) {
        if (!id || id > SlotCount || active_id_ != id) return false;
        auto& delivery = deliveries_[id - 1];
        if (delivery.phase != Phase::InitPending && delivery.phase != Phase::SipiPending)
            return false;
        delivery.phase = !delivered ? Phase::Failed :
            delivery.phase == Phase::InitPending ? Phase::InitDelivered : Phase::Complete;
        active_id_ = 0;
        return true;
    }

    Phase phase(uint32_t id) const {
        return id && id <= SlotCount ? deliveries_[id - 1].phase : Phase::Failed;
    }

private:
    Delivery deliveries_[SlotCount]{};
    uint32_t active_id_ = 0;
};

}
#endif
