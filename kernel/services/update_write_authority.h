#ifndef YUANXIANGOS_UPDATE_WRITE_AUTHORITY_H
#define YUANXIANGOS_UPDATE_WRITE_AUTHORITY_H

#include "update_fixture_layout.h"
#include "update_boot_policy.h"

namespace YuanxiangOS::Services::Update {

// Trusted serialized main context only. A write lease is tied to a
// particular media attachment and a durable Writing journal revision.
// This is an acceptance policy, not a production disk authorization API.
class WriteAuthority {
public:
    bool bind(uint64_t generation, bool authorized) {
        if (bound_ || !generation || !authorized) return false;
        generation_ = generation;
        bound_ = true;
        return true;
    }

    bool grant_candidate(uint64_t generation, const State& durable) {
        if (!current(generation) || candidate_ != Slot::None ||
            !valid(durable) || durable.phase != Phase::Writing ||
            durable.revision <= last_revision_) return false;
        active_ = durable.active;
        candidate_ = inactive(active_);
        last_revision_ = durable.revision;
        return true;
    }

    void revoke_candidate() {
        candidate_ = Slot::None;
        active_ = Slot::None;
    }

    void unbind() {
        revoke_candidate();
        generation_ = 0;
        last_revision_ = 0;
        bound_ = false;
    }

    bool current(uint64_t generation) const {
        return bound_ && generation && generation == generation_;
    }

    bool permits(uint64_t generation, uint64_t capacity, uint64_t lba,
                 uint32_t count) const {
        namespace L = FixtureLayout;
        if (!current(generation) || !L::writable_range(capacity, lba, count)) return false;
        if (L::within(L::JournalFirst, L::JournalSectors, lba, count)) return true;
        if (!valid_slot(candidate_) || !valid_slot(active_) || candidate_ == active_) return false;
        const uint64_t first = candidate_ == Slot::A ? L::SlotAFirst : L::SlotBFirst;
        return L::within(first, L::SlotSectors, lba, count);
    }

    bool candidate_granted() const { return valid_slot(candidate_); }
    uint64_t revision() const { return last_revision_; }

private:
    uint64_t generation_ = 0;
    uint64_t last_revision_ = 0;
    Slot active_ = Slot::None;
    Slot candidate_ = Slot::None;
    bool bound_ = false;
};

}
#endif
