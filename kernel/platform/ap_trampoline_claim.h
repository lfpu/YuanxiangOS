#ifndef YUANXIANGOS_PLATFORM_AP_TRAMPOLINE_CLAIM_H
#define YUANXIANGOS_PLATFORM_AP_TRAMPOLINE_CLAIM_H

#include "ap_trampoline_memory.h"

namespace YuanxiangOS::Platform::ApStartup {

enum class ClaimState : uint8_t {
    Empty,
    Claimed,
    Published,
    Quarantined
};

// This object tracks one dedicated trampoline page. It is not an allocator.
// The caller must separately prove platform RAM ownership and ensure that
// exactly one persistent instance owns the selected physical page.
// All operations are serialized by the BSP before AP startup.
class TrampolineClaim {
public:
    TrampolineClaim() = default;
    TrampolineClaim(const TrampolineClaim&) = delete;
    TrampolineClaim& operator=(const TrampolineClaim&) = delete;

    bool claim(const MemoryView& view, uint32_t address, bool exclusive_platform_ownership) {
        if (state_ != ClaimState::Empty || !exclusive_platform_ownership ||
            !eligible_page(view, address)) return false;
        uint8_t vector = 0;
        if (!startup_vector(address, vector)) return false;
        address_ = address;
        vector_ = vector;
        state_ = ClaimState::Claimed;
        return true;
    }

    bool publish() {
        if (state_ != ClaimState::Claimed) return false;
        state_ = ClaimState::Published;
        return true;
    }

    // A timeout does not prove that a late AP cannot execute the trampoline.
    // Published pages remain reserved for the lifetime of this boot.
    bool release_unpublished() {
        if (state_ == ClaimState::Empty) return true;
        if (state_ != ClaimState::Claimed) return false;
        address_ = 0;
        vector_ = 0;
        state_ = ClaimState::Empty;
        return true;
    }

    void quarantine() {
        if (state_ == ClaimState::Claimed || state_ == ClaimState::Published) {
            state_ = ClaimState::Quarantined;
        }
    }

    ClaimState state() const { return state_; }
    uint32_t address() const { return address_; }
    uint8_t vector() const { return vector_; }

private:
    ClaimState state_ = ClaimState::Empty;
    uint32_t address_ = 0;
    uint8_t vector_ = 0;
};

}
#endif
