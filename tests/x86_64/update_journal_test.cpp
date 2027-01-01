#include "../../kernel/services/update_journal.h"
#include "../../kernel/storage/block_write_policy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace U = YuanxiangOS::Services::Update;
namespace M = YuanxiangOS::Security::Update;
namespace S = YuanxiangOS::Storage;
namespace P = S::Persistent;
namespace B = S::BlockDevice;
namespace W = S::WritePolicy;
using J = U::JournalStatus;

constexpr size_t DiskBytes = W::FixtureSectors * W::SectorBytes;
struct FakeDisk {
    std::vector<uint8_t> durable = std::vector<uint8_t>(DiskBytes, 0);
    std::vector<uint8_t> cached = durable;
    uint32_t operations = 0;
    uint32_t fail_at = 0;
    unsigned fault_mode = 0;
};
static FakeDisk disk;
static P::Store store{};
static U::Journal journal;
static S::DeviceId device;
static constexpr S::Geometry geometry{W::FixtureSectors, 512, 8, false, true};

static bool ready(void*) { return true; }
static S::Result read_disk(void*, uint64_t lba, uint32_t count, void* output) {
    assert(lba < W::FixtureSectors && count <= W::FixtureSectors - lba);
    std::memcpy(output, disk.cached.data() + lba * 512, count * 512);
    return S::Result::Ok;
}
static S::Result write_disk(void*, uint64_t lba, uint32_t count, const void* input) {
    assert(W::permits(W::FixtureSectors, lba, count) && count == 1);
    const auto offset = lba * 512;
    if (++disk.operations == disk.fail_at) {
        const size_t bytes = disk.fault_mode == 1 ? 256 : disk.fault_mode == 2 ? 512 : 0;
        if (bytes) {
            std::memcpy(disk.cached.data() + offset, input, bytes);
            std::memcpy(disk.durable.data() + offset, input, bytes);
        }
        return S::Result::IoError;
    }
    std::memcpy(disk.cached.data() + offset, input, 512);
    return S::Result::Ok;
}
static S::Result flush_disk(void*) {
    if (++disk.operations == disk.fail_at) {
        if (disk.fault_mode == 2) disk.durable = disk.cached;
        return S::Result::IoError;
    }
    disk.durable = disk.cached;
    return S::Result::Ok;
}
static const S::Operations ops{ready, read_disk, write_disk, flush_disk};

static M::Manifest manifest(uint64_t release) {
    M::Manifest output{};
    output.purpose = M::Purpose::System;
    output.release = release;
    output.image_bytes = 4096;
    for (unsigned i = 0; i < 32; ++i) output.digest[i] = uint8_t(release + i);
    return output;
}
static U::State snapshot() {
    U::State state{};
    assert(journal.snapshot(state) == J::Ok);
    return state;
}
static void reopen(const std::vector<uint8_t>& durable) {
    journal.unbind();
    P::close(store);
    assert(B::detach(device, ops, &disk));
    disk.durable = durable;
    disk.cached = disk.durable;
    disk.operations = disk.fail_at = disk.fault_mode = 0;
    assert(B::reattach(device, geometry, ops, &disk));
    assert(P::open(store, device, W::FirstWritableSector) == P::Status::Ok);
    assert(journal.bind(store) == J::Ok);
}

int main() {
    for (unsigned i = 0; i < 512; ++i)
        disk.durable[W::SignatureSector * 512 + i] = W::signature_byte(i);
    disk.cached = disk.durable;
    device = B::register_device("update-test", geometry, ops, &disk);
    assert(device);
    assert(P::initialize_blank(store, device, W::FirstWritableSector) == P::Status::Ok);
    assert(journal.bind(store) == J::InvalidState);
    const auto confirmed = manifest(41);
    const auto candidate = manifest(42);
    const auto expected = U::identity(candidate);
    const U::State initial{1, U::Slot::A, U::Phase::Confirmed, 0, U::identity(confirmed), {}};
    uint8_t wire[U::StateBytes]{};
    assert(U::encode_state(initial, wire, sizeof(wire)));
    assert(P::commit(store, wire, sizeof(wire)) == P::Status::Ok);
    assert(journal.bind(store) == J::Ok);
    assert(journal.begin(candidate, U::Slot::A) == J::InvalidState);
    assert(journal.begin(candidate, U::Slot::B) == J::Ok);
    assert(journal.finish(U::Slot::B, expected) == J::Ok);
    assert(snapshot().phase == U::Phase::Pending);
    const auto baseline = disk.durable;
    std::puts("PASS 1: durable journal binding and pending publication");

    unsigned passed = 0;
    for (unsigned mode = 0; mode < 3; ++mode) {
        for (uint32_t boundary = 1; boundary <= 20; ++boundary) {
            reopen(baseline);
            disk.fail_at = boundary;
            disk.fault_mode = mode;
            U::BootDecision decision{};
            assert(journal.trial(expected, decision) == J::StorageFailure);
            assert(decision.target == U::BootTarget::Halt);
            assert(disk.operations == boundary);
            assert(journal.trial(expected, decision) == J::RecoveryRequired);
            assert(disk.operations == boundary);
            U::State inaccessible{};
            assert(journal.snapshot(inaccessible) == J::RecoveryRequired);
            const auto persisted = disk.durable;
            reopen(persisted);
            const auto recovered = snapshot();
            if (recovered.phase == U::Phase::Pending) {
                assert(recovered.revision == 3 && recovered.attempts == 2);
            } else {
                assert(boundary >= 19);
                assert(recovered.phase == U::Phase::Trial && recovered.revision == 4 && recovered.attempts == 1);
            }
            if (boundary <= 18) assert(recovered.phase == U::Phase::Pending);
            assert(recovered.active == U::Slot::A && recovered.confirmed.release == 41);
            assert(U::same_identity(recovered.candidate, expected));
            ++passed;
        }
    }
    assert(passed == 60);
    std::puts("PASS 2: 60 interrupted trial commits; no unauthorized boot decision");

    reopen(baseline);
    U::BootDecision decision{};
    assert(journal.trial(expected, decision) == J::Ok);
    assert(decision.target == U::BootTarget::Candidate && decision.slot == U::Slot::B);
    assert(decision.revision == 4 && snapshot().attempts == 1);
    const auto first_trial = disk.durable;
    reopen(first_trial);
    assert(journal.trial(expected, decision) == J::Ok);
    assert(decision.revision == 5 && snapshot().attempts == 0);
    const auto exhausted = disk.durable;
    reopen(exhausted);
    assert(journal.trial(expected, decision) == J::InvalidState);
    assert(decision.target == U::BootTarget::Halt);
    assert(journal.rollback() == J::Ok);
    assert(snapshot().active == U::Slot::A && snapshot().confirmed.release == 41);
    std::puts("PASS 3: reboot consumes attempts persistently and preserves fallback");

    reopen(first_trial);
    assert(journal.confirm_boot(U::Slot::B, 3, expected, true) == J::InvalidState);
    assert(journal.confirm_boot(U::Slot::B, 4, expected, false) == J::InvalidState);
    assert(journal.confirm_boot(U::Slot::B, 4, expected, true) == J::Ok);
    const auto successful = disk.durable;
    reopen(successful);
    assert(snapshot().active == U::Slot::B && snapshot().confirmed.release == 42);
    assert(journal.begin(confirmed, U::Slot::A) == J::InvalidState);
    std::puts("PASS 4: durable confirmation and installed release floor");

    reopen(baseline);
    assert(B::detach(device, ops, &disk));
    assert(B::reattach(device, geometry, ops, &disk));
    assert(journal.trial(expected, decision) == J::Stale);
    assert(decision.target == U::BootTarget::Halt && disk.operations == 0);
    assert(journal.trial(expected, decision) == J::RecoveryRequired);
    std::puts("PASS 5: media generation changes revoke journal authority");

    reopen(baseline);
    assert(U::encode_state(snapshot(), wire, sizeof(wire)));
    assert(P::commit(store, wire, sizeof(wire)) == P::Status::Ok);
    assert(journal.trial(expected, decision) == J::Stale);
    assert(decision.target == U::BootTarget::Halt);
    journal.unbind();
    P::close(store);
    std::puts("PASS 6: unexpected external commits invalidate journal snapshot");
    std::puts("Update journal: PASS 6/6, including 60 fault-injection cases");
}
