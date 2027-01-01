#ifndef YUANXIANGOS_UPDATE_TRANSACTION_H
#define YUANXIANGOS_UPDATE_TRANSACTION_H

#include "update_journal.h"
#include "../security/update_ed25519.h"

namespace YuanxiangOS::Services::Update {

constexpr uint32_t TransferBytes = 4096;

enum class TransactionStatus : uint8_t {
    Ok, Busy, InvalidState, InvalidArgument, Unconfigured,
    VerificationFailed, JournalFailure, MediaChanged, IoFailure,
    ReadbackMismatch, RecoveryRequired
};

// Trusted supervisor-owned backend. These callbacks must address only
// explicitly reserved slots. They must never accept arbitrary user paths,
// physical addresses or device IDs. Context remains valid while bound.
struct ImageStorage {
    void* context;
    bool (*current)(void* context, uint64_t generation);
    bool (*capacity)(void* context, Slot slot, uint64_t& bytes);
    bool (*write)(void* context, Slot slot, uint64_t offset, const void* data, uint32_t bytes);
    bool (*read)(void* context, Slot slot, uint64_t offset, void* data, uint32_t bytes);
    bool (*flush)(void* context, Slot slot);
};

// One bounded image operation per step. The caller owns immutable source
// memory until completion or explicit detach. All calls are serialized.
// This transaction does not grant a boot decision or expose disk syscalls.
class Transaction {
public:
    enum class Stage : uint8_t { Idle, Writing, Flushing, Reading, Publishing, Complete, Failed };
    Transaction() = default;
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    TransactionStatus start(Journal& journal, const ImageStorage& storage,
                            uint64_t generation, const uint8_t* envelope,
                            size_t envelope_bytes, const uint8_t* image,
                            size_t image_bytes, const uint8_t* trusted_key,
                            size_t key_bytes) {
        if (stage_ != Stage::Idle) return TransactionStatus::Busy;
        if (!storage.current || !storage.capacity || !storage.write || !storage.read ||
            !storage.flush || !generation) return TransactionStatus::Unconfigured;
        if (!image || !image_bytes || image_bytes > Manifest::MaxImageBytes)
            return TransactionStatus::InvalidArgument;
        State snapshot{};
        if (journal.snapshot(snapshot) != JournalStatus::Ok || snapshot.phase != Phase::Confirmed)
            return TransactionStatus::InvalidState;
        Manifest::Manifest verified{};
        if (Manifest::verify(envelope, envelope_bytes, image, image_bytes, trusted_key,
                             key_bytes, Manifest::verify_ed25519, Manifest::Purpose::System,
                             snapshot.confirmed.release, verified) != Manifest::Result::Ok)
            return TransactionStatus::VerificationFailed;
        const Slot target = inactive(snapshot.active);
        uint64_t capacity = 0;
        if (!storage.current(storage.context, generation)) return TransactionStatus::MediaChanged;
        if (!storage.capacity(storage.context, target, capacity) || image_bytes > capacity)
            return TransactionStatus::InvalidArgument;
        // Never begin writing until the Writing state is durable.
        if (journal.begin(verified, target) != JournalStatus::Ok)
            return TransactionStatus::JournalFailure;
        journal_ = &journal;
        storage_ = storage;
        generation_ = generation;
        source_ = image;
        size_ = image_bytes;
        expected_ = identity(verified);
        target_ = target;
        revision_ = snapshot.revision + 1;
        offset_ = 0;
        stage_ = Stage::Writing;
        return TransactionStatus::Ok;
    }

    TransactionStatus step() {
        if (stage_ == Stage::Failed) return TransactionStatus::RecoveryRequired;
        if (stage_ == Stage::Complete) return TransactionStatus::Ok;
        if (stage_ == Stage::Idle || !journal_) return TransactionStatus::InvalidState;
        if (!storage_.current(storage_.context, generation_))
            return fail(TransactionStatus::MediaChanged);
        State snapshot{};
        if (journal_->snapshot(snapshot) != JournalStatus::Ok || snapshot.phase != Phase::Writing ||
            snapshot.revision != revision_ || inactive(snapshot.active) != target_ ||
            !same_identity(snapshot.candidate, expected_))
            return fail(TransactionStatus::JournalFailure);
        if (stage_ == Stage::Writing) {
            const uint32_t bytes = chunk();
            if (!storage_.write(storage_.context, target_, offset_, source_ + offset_, bytes))
                return fail(TransactionStatus::IoFailure);
            offset_ += bytes;
            if (offset_ == size_) stage_ = Stage::Flushing;
        } else if (stage_ == Stage::Flushing) {
            if (!storage_.flush(storage_.context, target_)) return fail(TransactionStatus::IoFailure);
            offset_ = 0;
            stage_ = Stage::Reading;
        } else if (stage_ == Stage::Reading) {
            const uint32_t bytes = chunk();
            if (!storage_.read(storage_.context, target_, offset_, scratch_, bytes))
                return fail(TransactionStatus::IoFailure);
            uint8_t difference = 0;
            for (uint32_t i = 0; i < bytes; ++i) difference |= scratch_[i] ^ source_[offset_ + i];
            if (difference) return fail(TransactionStatus::ReadbackMismatch);
            offset_ += bytes;
            if (offset_ == size_) stage_ = Stage::Publishing;
        } else if (stage_ == Stage::Publishing) {
            // Recheck the immutable source identity before publishing.
            // Byte-for-byte readback matched this source across every chunk.
            uint8_t digest[32]{};
            if (!Security::Sha256::digest(source_, size_, digest) ||
                !Security::Sha256::equal(digest, expected_.digest))
                return fail(TransactionStatus::VerificationFailed);
            if (journal_->finish(target_, expected_) != JournalStatus::Ok)
                return fail(TransactionStatus::JournalFailure);
            stage_ = Stage::Complete;
            clear_resources();
            return TransactionStatus::Ok;
        } else {
            return fail(TransactionStatus::InvalidState);
        }
        if (!storage_.current(storage_.context, generation_))
            return fail(TransactionStatus::MediaChanged);
        return TransactionStatus::Ok;
    }

    Stage stage() const { return stage_; }
    uint64_t progress() const { return offset_; }

    // Detach releases volatile references only. It must not implicitly
    // publish, erase or roll back a durable Writing record.
    void detach() {
        clear_resources();
        stage_ = Stage::Idle;
    }

private:
    uint32_t chunk() const {
        const uint64_t remaining = size_ - offset_;
        return remaining > TransferBytes ? TransferBytes : static_cast<uint32_t>(remaining);
    }
    void clear_resources() {
        journal_ = nullptr;
        storage_ = {};
        generation_ = 0;
        source_ = nullptr;
        size_ = offset_ = revision_ = 0;
        expected_ = {};
        target_ = Slot::None;
        for (auto& byte : scratch_) byte = 0;
    }
    TransactionStatus fail(TransactionStatus result) {
        clear_resources();
        stage_ = Stage::Failed;
        return result;
    }

    Journal* journal_ = nullptr;
    ImageStorage storage_{};
    uint64_t generation_ = 0;
    const uint8_t* source_ = nullptr;
    uint64_t size_ = 0;
    uint64_t offset_ = 0;
    uint64_t revision_ = 0;
    ImageIdentity expected_{};
    Slot target_ = Slot::None;
    Stage stage_ = Stage::Idle;
    uint8_t scratch_[TransferBytes]{};
};

} // namespace YuanxiangOS::Services::Update
#endif
