#ifndef YUANXIANGOS_UPDATE_JOURNAL_H
#define YUANXIANGOS_UPDATE_JOURNAL_H

#include "update_state_encoding.h"
#include "../storage/persistent_store.h"

namespace YuanxiangOS::Services::Update {

namespace P = Storage::Persistent;

enum class JournalStatus : uint8_t {
    Ok, Unbound, Busy, InvalidState, Stale, ReadOnly, StorageFailure, RecoveryRequired
};

// Exclusively owned by the trusted update supervisor in serialized context.
// The underlying Store must remain alive until unbind. No implicit formatting.
class Journal {
public:
    Journal() = default;
    Journal(const Journal&) = delete;
    Journal& operator=(const Journal&) = delete;

    JournalStatus bind(P::Store& store) {
        if (store_) return JournalStatus::Busy;
        if (!store.ready || store.failed || !store.sequence) return JournalStatus::InvalidState;
        uint8_t wire[StateBytes]{};
        uint32_t transferred = 0;
        if (store.length != StateBytes) return JournalStatus::InvalidState;
        const auto result = P::read(store, 0, wire, sizeof(wire), transferred);
        if (result != P::Status::Ok) return JournalStatus::StorageFailure;
        State decoded{};
        if (transferred != StateBytes || !decode_state(wire, transferred, decoded))
            return JournalStatus::InvalidState;
        store_ = &store;
        state_ = decoded;
        sequence_ = store.sequence;
        generation_ = store.generation;
        failed_ = false;
        return JournalStatus::Ok;
    }

    void unbind() {
        store_ = nullptr;
        state_ = {};
        sequence_ = 0;
        generation_ = 0;
        failed_ = false;
    }

    JournalStatus snapshot(State& output) {
        output = {};
        const auto result = health();
        if (result != JournalStatus::Ok) return result;
        output = state_;
        return JournalStatus::Ok;
    }

    bool bound_to(Storage::DeviceId device, Storage::MediaGeneration generation) {
        return health() == JournalStatus::Ok && store_->device == device &&
               generation_ == generation;
    }

    // Public transitions derive their proposed state from the last durable
    // snapshot. No raw state replacement interface is exposed.
    JournalStatus begin(const Manifest::Manifest& verified, Slot target) {
        const auto result = health();
        if (result != JournalStatus::Ok) return result;
        State next{};
        if (begin_update(state_, verified, target, next) != Status::Ok) return JournalStatus::InvalidState;
        return persist(next);
    }

    JournalStatus finish(Slot target, const ImageIdentity& verified_readback) {
        const auto result = health();
        if (result != JournalStatus::Ok) return result;
        State next{};
        if (finish_write(state_, target, verified_readback, next) != Status::Ok) return JournalStatus::InvalidState;
        return persist(next);
    }

    JournalStatus trial(const ImageIdentity& verified, BootDecision& decision) {
        decision = {BootTarget::Halt, Slot::None, 0, {}};
        const auto result = health();
        if (result != JournalStatus::Ok) return result;
        State next{};
        if (consume_attempt(state_, verified, next) != Status::Ok) return JournalStatus::InvalidState;
        const auto committed = persist(next);
        if (committed != JournalStatus::Ok) return committed;
        decision = {BootTarget::Candidate, inactive(state_.active), state_.revision, state_.candidate};
        return JournalStatus::Ok;
    }

    JournalStatus confirm_boot(Slot running, uint64_t boot_revision,
                               const ImageIdentity& observed, bool healthy) {
        const auto result = health();
        if (result != JournalStatus::Ok) return result;
        State next{};
        if (confirm(state_, running, boot_revision, observed, healthy, next) != Status::Ok)
            return JournalStatus::InvalidState;
        return persist(next);
    }

    JournalStatus rollback() {
        const auto result = health();
        if (result != JournalStatus::Ok) return result;
        State next{};
        if (abandon(state_, next) != Status::Ok) return JournalStatus::InvalidState;
        return persist(next);
    }

private:
    JournalStatus health() {
        if (!store_) return JournalStatus::Unbound;
        if (failed_) return JournalStatus::RecoveryRequired;
        if (!store_->ready || store_->failed || store_->sequence != sequence_ ||
            store_->generation != generation_ ||
            !Storage::BlockDevice::media_current(store_->device, generation_)) {
            failed_ = true;
            return JournalStatus::Stale;
        }
        return JournalStatus::Ok;
    }

    JournalStatus persist(const State& next) {
        const auto checked = health();
        if (checked != JournalStatus::Ok) return checked;
        if (store_->read_only) return JournalStatus::ReadOnly;
        uint8_t wire[StateBytes]{};
        if (state_.revision == UINT64_MAX || next.revision != state_.revision + 1 ||
            !encode_state(next, wire, sizeof(wire))) return JournalStatus::InvalidState;
        const auto committed = P::commit(*store_, wire, sizeof(wire));
        if (committed != P::Status::Ok) {
            // Do not automatically retry an uncertain write or expose a
            // proposed revision. Reopen storage and bind a fresh snapshot.
            failed_ = true;
            return JournalStatus::StorageFailure;
        }
        if (sequence_ == UINT64_MAX || store_->sequence != sequence_ + 1 ||
            store_->generation != generation_ ||
            !Storage::BlockDevice::media_current(store_->device, generation_)) {
            failed_ = true;
            return JournalStatus::RecoveryRequired;
        }
        state_ = next;
        sequence_ = store_->sequence;
        return JournalStatus::Ok;
    }

    P::Store* store_ = nullptr;
    State state_{};
    uint64_t sequence_ = 0;
    Storage::MediaGeneration generation_ = 0;
    bool failed_ = false;
};

} // namespace YuanxiangOS::Services::Update
#endif
