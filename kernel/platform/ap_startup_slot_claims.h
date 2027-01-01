#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_SLOT_CLAIMS_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_SLOT_CLAIMS_H

#include "ap_startup_slots.h"
#include "ap_trampoline_claim.h"

namespace YuanxiangOS::Platform::ApStartup {

// BSP-owned fixed-slot claim registry. The caller must establish actual
// loader ownership independently for each page before requesting a claim.
// A published or quarantined page remains unavailable for this entire boot.
class StartupSlotClaims {
public:
    StartupSlotClaims() = default;
    StartupSlotClaims(const StartupSlotClaims&) = delete;
    StartupSlotClaims& operator=(const StartupSlotClaims&) = delete;

    bool initialize(const CpuRuntime::Table& table) {
        return slots_.initialize(table);
    }

    uint32_t count() const { return slots_.count(); }
    const StartupSlot* slot(uint32_t id) const { return slots_.get(id); }
    const TrampolineClaim* get(uint32_t id) const {
        return slots_.get(id) ? &claims_[id - 1] : nullptr;
    }

    bool acquire(uint32_t id, uint32_t apic_id, uint32_t address,
                 const MemoryView& view, bool loader_ownership_verified) {
        const auto* target = match(id, apic_id, address);
        if (!target || target->state != SlotState::Planned || !loader_ownership_verified)
            return false;
        return claims_[id - 1].claim(view, address, true);
    }

    bool release_unpublished(uint32_t id, uint32_t apic_id, bool payload_restored) {
        const auto* target = slots_.get(id);
        if (!target || target->apic_id != apic_id || target->state != SlotState::Planned)
            return false;
        auto& claim = claims_[id - 1];
        if (claim.state() != ClaimState::Claimed) return false;
        if (!payload_restored) {
            claim.quarantine();
            return false;
        }
        return claim.release_unpublished();
    }

    bool publish(uint32_t id, uint32_t apic_id) {
        const auto* target = slots_.get(id);
        if (!target || target->apic_id != apic_id || target->state != SlotState::Planned)
            return false;
        auto& claim = claims_[id - 1];
        if (claim.state() != ClaimState::Claimed || claim.address() != target->address ||
            claim.vector() != target->vector) return false;
        // Both transitions are BSP serialized. Failure retains ownership.
        if (!claim.publish()) return false;
        if (!slots_.publish(id, apic_id)) {
            claim.quarantine();
            return false;
        }
        return true;
    }

    bool confirm_parked(uint32_t id, uint32_t apic_id) {
        const auto* claim = get(id);
        return claim && claim->state() == ClaimState::Published &&
            slots_.confirm_parked(id, apic_id);
    }

    bool mark_uncertain(uint32_t id, uint32_t apic_id) {
        // Published metadata stays immutable for any potentially late AP.
        const auto* claim = get(id);
        return claim && claim->state() == ClaimState::Published &&
            slots_.mark_uncertain(id, apic_id);
    }

private:
    const StartupSlot* match(uint32_t id, uint32_t apic_id, uint32_t address) const {
        const auto* target = slots_.get(id);
        return target && target->apic_id == apic_id && target->address == address ? target : nullptr;
    }

    StartupSlots slots_{};
    TrampolineClaim claims_[SlotCount]{};
};

}
#endif
