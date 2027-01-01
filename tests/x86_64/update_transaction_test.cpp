#include "../../kernel/services/update_transaction.h"
#include "../../kernel/storage/block_write_policy.h"
#include "update_vectors.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace U = YuanxiangOS::Services::Update;
namespace M = YuanxiangOS::Security::Update;
namespace V = UpdateVectors;
namespace S = YuanxiangOS::Storage;
namespace P = S::Persistent;
namespace B = S::BlockDevice;
namespace W = S::WritePolicy;
using T = U::TransactionStatus;
using J = U::JournalStatus;

constexpr uint32_t ImageBytes = 8193;
constexpr uint32_t SlotBytes = 16384;
static std::vector<uint8_t> disk(W::FixtureSectors * 512, 0);
static P::Store store{};
static U::Journal journal;
static U::Transaction transaction;
static uint8_t image[ImageBytes];
static uint8_t active[SlotBytes];
static uint8_t candidate[SlotBytes];
static uint8_t durable[SlotBytes];
static uint64_t generation = 1;
static uint64_t available = SlotBytes;
static unsigned operations = 0;
static unsigned fail_at = 0;
static unsigned journal_writes = 0;
static bool journal_fail = false;
static bool corrupt_readback = false;
static bool change_on_flush = false;
static S::DeviceId device;

static bool ready(void*) { return true; }
static S::Result disk_read(void*, uint64_t lba, uint32_t count, void* output) {
    assert(lba < W::FixtureSectors && count <= W::FixtureSectors - lba);
    std::memcpy(output, disk.data() + lba * 512, count * 512);
    return S::Result::Ok;
}
static S::Result disk_write(void*, uint64_t lba, uint32_t count, const void* input) {
    assert(W::permits(W::FixtureSectors, lba, count));
    ++journal_writes;
    if (journal_fail) return S::Result::IoError;
    std::memcpy(disk.data() + lba * 512, input, count * 512);
    return S::Result::Ok;
}
static S::Result disk_flush(void*) { return S::Result::Ok; }
static const S::Operations disk_ops{ready, disk_read, disk_write, disk_flush};

static bool current(void*, uint64_t expected) { return generation == expected; }
static bool capacity(void*, U::Slot slot, uint64_t& bytes) {
    assert(slot == U::Slot::B);
    bytes = available;
    return true;
}
static bool write_image(void*, U::Slot slot, uint64_t offset, const void* data, uint32_t bytes) {
    assert(slot == U::Slot::B && bytes && bytes <= U::TransferBytes);
    assert(offset <= SlotBytes && bytes <= SlotBytes - offset);
    U::State state{};
    assert(journal.snapshot(state) == J::Ok && state.phase == U::Phase::Writing);
    if (++operations == fail_at) return false;
    std::memcpy(candidate + offset, data, bytes);
    return true;
}
static bool read_image(void*, U::Slot slot, uint64_t offset, void* data, uint32_t bytes) {
    assert(slot == U::Slot::B && bytes && bytes <= U::TransferBytes);
    assert(offset <= SlotBytes && bytes <= SlotBytes - offset);
    if (++operations == fail_at) return false;
    std::memcpy(data, durable + offset, bytes);
    if (corrupt_readback && offset == 4096) *static_cast<uint8_t*>(data) ^= 1;
    return true;
}
static bool flush_image(void*, U::Slot slot) {
    assert(slot == U::Slot::B);
    if (++operations == fail_at) return false;
    std::memcpy(durable, candidate, sizeof(durable));
    if (change_on_flush) ++generation;
    return true;
}
static const U::ImageStorage backend{nullptr, current, capacity, write_image, read_image, flush_image};

static U::State state() {
    U::State result{};
    assert(journal.snapshot(result) == J::Ok);
    return result;
}
static void check_active() {
    for (const auto byte : active) assert(byte == 0xa5);
}
static T start(const uint8_t* envelope = V::ValidEnvelope, const uint8_t* key = V::TrustedKey) {
    return transaction.start(journal, backend, generation, envelope, M::EnvelopeBytes,
                             image, sizeof(image), key, M::PublicKeyBytes);
}
static void reset(const std::vector<uint8_t>& baseline) {
    transaction.detach();
    journal.unbind();
    P::close(store);
    disk = baseline;
    assert(P::open(store, device, W::FirstWritableSector) == P::Status::Ok);
    assert(journal.bind(store) == J::Ok);
    std::memset(candidate, 0xcc, sizeof(candidate));
    std::memset(durable, 0xcc, sizeof(durable));
    operations = fail_at = journal_writes = 0;
    journal_fail = corrupt_readback = change_on_flush = false;
    available = SlotBytes;
    ++generation;
    check_active();
}

int main() {
    std::memset(active, 0xa5, sizeof(active));
    for (unsigned i = 0; i < ImageBytes; ++i)
        image[i] = uint8_t(i * 73u + (i >> 3u) * 19u + 7u);
    for (unsigned i = 0; i < 512; ++i)
        disk[W::SignatureSector * 512 + i] = W::signature_byte(i);
    const S::Geometry geometry{W::FixtureSectors, 512, 8, false, true};
    device = B::register_device("update-transaction", geometry, disk_ops, nullptr);
    assert(device);
    assert(P::initialize_blank(store, device, W::FirstWritableSector) == P::Status::Ok);
    U::State initial{};
    initial.revision = 1;
    initial.active = U::Slot::A;
    initial.phase = U::Phase::Confirmed;
    initial.confirmed.release = 41;
    assert(YuanxiangOS::Security::Sha256::digest(active, sizeof(active), initial.confirmed.digest));
    uint8_t wire[U::StateBytes]{};
    assert(U::encode_state(initial, wire, sizeof(wire)));
    assert(P::commit(store, wire, sizeof(wire)) == P::Status::Ok);
    const auto baseline = disk;
    reset(baseline);
    assert(start(V::ForeignEnvelope) == T::VerificationFailed);
    assert(start(V::NoncanonicalSignature) == T::VerificationFailed);
    assert(start(V::RecoveryEnvelope) == T::VerificationFailed);
    assert(start(V::ReplayEnvelope) == T::VerificationFailed);
    assert(start(V::ValidEnvelope, V::ForeignKey) == T::VerificationFailed);
    available = ImageBytes - 1;
    assert(start() == T::InvalidArgument);
    assert(operations == 0 && journal_writes == 0 && state().revision == 1);
    std::puts("PASS 1: rejected image and capacity checks perform zero writes");

    reset(baseline);
    assert(start() == T::Ok);
    assert(start() == T::Busy && operations == 0);
    assert(state().phase == U::Phase::Writing);
    for (unsigned i = 0; i < 8; ++i) {
        assert(transaction.step() == T::Ok);
        assert(operations == (i < 7 ? i + 1 : 7));
    }
    assert(transaction.stage() == U::Transaction::Stage::Complete);
    assert(state().phase == U::Phase::Pending && state().attempts == 2);
    assert(std::memcmp(durable, image, sizeof(image)) == 0);
    for (unsigned i = ImageBytes; i < SlotBytes; ++i) assert(durable[i] == 0xcc);
    check_active();
    assert(transaction.step() == T::Ok && operations == 7);
    std::puts("PASS 2: complete signed update, bounded writes, flush, readback and publication");

    for (unsigned boundary = 1; boundary <= 7; ++boundary) {
        reset(baseline);
        fail_at = boundary;
        assert(start() == T::Ok);
        for (unsigned i = 1; i < boundary; ++i) assert(transaction.step() == T::Ok);
        assert(transaction.step() == T::IoFailure);
        assert(transaction.stage() == U::Transaction::Stage::Failed);
        assert(transaction.step() == T::RecoveryRequired && operations == boundary);
        assert(state().phase == U::Phase::Writing);
        assert(state().active == U::Slot::A);
        check_active();
    }
    std::puts("PASS 3: all seven image I/O failure boundaries fail closed");

    reset(baseline);
    corrupt_readback = true;
    assert(start() == T::Ok);
    for (unsigned i = 0; i < 5; ++i) assert(transaction.step() == T::Ok);
    assert(transaction.step() == T::ReadbackMismatch);
    assert(state().phase == U::Phase::Writing);
    std::puts("PASS 4: corrupted readback cannot publish pending state");

    reset(baseline);
    assert(start() == T::Ok);
    ++generation;
    assert(transaction.step() == T::MediaChanged && operations == 0);
    reset(baseline);
    change_on_flush = true;
    assert(start() == T::Ok);
    for (unsigned i = 0; i < 3; ++i) assert(transaction.step() == T::Ok);
    assert(transaction.step() == T::MediaChanged && operations == 4);
    assert(state().phase == U::Phase::Writing);
    std::puts("PASS 5: media generation changes before and during I/O revoke authority");

    reset(baseline);
    assert(start() == T::Ok);
    assert(journal.rollback() == J::Ok);
    assert(transaction.step() == T::JournalFailure && operations == 0);
    reset(baseline);
    journal_fail = true;
    assert(start() == T::JournalFailure && operations == 0);
    reset(baseline);
    assert(start() == T::Ok);
    for (unsigned i = 0; i < 7; ++i) assert(transaction.step() == T::Ok);
    journal_fail = true;
    assert(transaction.step() == T::JournalFailure);
    assert(transaction.step() == T::RecoveryRequired && operations == 7);
    std::puts("PASS 6: journal failure and unexpected state changes prevent action");

    reset(baseline);
    assert(start() == T::Ok);
    assert(transaction.step() == T::Ok);
    transaction.detach();
    assert(transaction.stage() == U::Transaction::Stage::Idle);
    assert(transaction.step() == T::InvalidState);
    assert(start() == T::InvalidState);
    assert(state().phase == U::Phase::Writing && operations == 1);
    assert(journal.rollback() == J::Ok);
    assert(state().phase == U::Phase::Confirmed);
    check_active();
    journal.unbind();
    P::close(store);
    std::puts("PASS 7: detach releases references without implicit rollback or publication");
    std::puts("Update transaction: PASS 7/7");
}
