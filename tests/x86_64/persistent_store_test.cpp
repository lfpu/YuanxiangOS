#include "../../kernel/storage/persistent_store.h"
#include "../../kernel/storage/block_write_policy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace S = YuanxiangOS::Storage;
namespace P = S::Persistent;
namespace B = S::BlockDevice;
namespace W = S::WritePolicy;
using P::Status;

constexpr uint64_t First = W::FirstWritableSector;
constexpr uint32_t DiskBytes = W::FixtureSectors * W::SectorBytes;

// Separate volatile and durable disk images model acknowledged Flush.
// A failed operation may have modified volatile state or durable sectors.
struct FakeDisk {
    std::vector<uint8_t> durable = std::vector<uint8_t>(DiskBytes, 0);
    std::vector<uint8_t> cached = durable;
    bool online = true;
    uint32_t operations = 0;
    uint32_t reads = 0;
    uint32_t writes = 0;
    uint32_t flushes = 0;
    uint32_t fail_at = 0;
    uint64_t fail_read_lba = UINT64_MAX;
    unsigned fault_mode = 0;
};

static FakeDisk disk;
static P::Store store{};
static P::Store other{};
static S::DeviceId device;
static uint8_t old_payload[P::MaxPayloadBytes];
static uint8_t new_payload[P::MaxPayloadBytes];
static uint8_t output[P::MaxPayloadBytes];

static bool ready(void* context) {
    return static_cast<FakeDisk*>(context)->online;
}

static S::Result read_disk(void* context, uint64_t lba, uint32_t count, void* destination) {
    auto& d = *static_cast<FakeDisk*>(context);
    ++d.reads;
    assert(lba < W::FixtureSectors && count <= W::FixtureSectors - lba);
    if (!d.online) return S::Result::DeviceFailed;
    if (d.fail_read_lba >= lba && d.fail_read_lba - lba < count)
        return S::Result::IoError;
    std::memcpy(destination, d.cached.data() + lba * W::SectorBytes, count * W::SectorBytes);
    return S::Result::Ok;
}

static S::Result write_disk(void* context, uint64_t lba, uint32_t count, const void* source) {
    auto& d = *static_cast<FakeDisk*>(context);
    ++d.writes;
    ++d.operations;
    assert(W::permits(W::FixtureSectors, lba, count));
    assert(count == 1);
    const auto offset = lba * W::SectorBytes;
    if (d.operations == d.fail_at) {
        if (d.fault_mode == 1) {
            // Torn sector becomes durable before the failed request returns.
            std::memcpy(d.cached.data() + offset, source, 256);
            std::memcpy(d.durable.data() + offset, source, 256);
        } else if (d.fault_mode == 2) {
            std::memcpy(d.cached.data() + offset, source, W::SectorBytes);
            std::memcpy(d.durable.data() + offset, source, W::SectorBytes);
        }
        return S::Result::IoError;
    }
    std::memcpy(d.cached.data() + offset, source, W::SectorBytes);
    return S::Result::Ok;
}

static S::Result flush_disk(void* context) {
    auto& d = *static_cast<FakeDisk*>(context);
    ++d.flushes;
    ++d.operations;
    if (d.operations == d.fail_at) {
        if (d.fault_mode == 2) d.durable = d.cached;
        return S::Result::IoError;
    }
    d.durable = d.cached;
    return S::Result::Ok;
}

static const S::Operations ops{ready, read_disk, write_disk, flush_disk};
static const S::Geometry geometry{W::FixtureSectors, W::SectorBytes, 8, false, true};

static void reset_counters() {
    disk.operations = disk.reads = disk.writes = disk.flushes = 0;
    disk.fail_at = 0;
    disk.fail_read_lba = UINT64_MAX;
    disk.fault_mode = 0;
}

static void power_cycle() {
    P::close(store);
    P::close(other);
    assert(B::detach(device, ops, &disk));
    disk.cached = disk.durable;
    reset_counters();
    assert(B::reattach(device, geometry, ops, &disk));
}

static void expect_payload(const uint8_t* expected, uint32_t length) {
    uint32_t bytes = 0;
    std::memset(output, 0xcc, sizeof(output));
    assert(P::read(store, 0, output, sizeof(output), bytes) == Status::Ok);
    assert(bytes == length);
    assert(std::memcmp(output, expected, length) == 0);
    for (uint32_t i = length; i < sizeof(output); ++i) assert(output[i] == 0xcc);
}

static void test_layout() {
    uint8_t sector[P::SectorSize]{};
    P::Commit decoded{};
    const P::Commit expected{42, P::MaxPayloadBytes, 0x12345678u};
    assert(P::blank(sector));
    assert(!P::decode_commit(sector, decoded));
    assert(P::encode_commit(sector, expected));
    assert(P::decode_commit(sector, decoded));
    assert(decoded.sequence == expected.sequence);
    assert(decoded.length == expected.length);
    assert(decoded.payload_crc == expected.payload_crc);
    for (uint32_t i = 0; i < sizeof(sector); ++i) {
        sector[i] ^= 1;
        assert(!P::decode_commit(sector, decoded));
        sector[i] ^= 1;
    }
    assert(!P::encode_commit(sector, {0, 0, 0}));
    assert(!P::encode_commit(sector, {1, P::MaxPayloadBytes + 1, 0}));
    std::puts("[PASS] Persistent commit encoding, CRC and 512 single-byte corruption cases");
}

static void test_basic() {
    assert(P::open(store, device, First - 1) == Status::InvalidArgument);
    assert(P::open(store, device, UINT64_MAX) == Status::InvalidArgument);
    assert(P::open(store, device, First) == Status::Unformatted);
    assert(disk.writes == 0 && disk.flushes == 0);
    assert(P::initialize_blank(store, device, First) == Status::Ok);
    assert(store.sequence == 1 && store.length == 0 && store.active_slot == 0);
    assert(P::open(other, device, First) == Status::Busy);
    assert(P::initialize_blank(other, device, First) == Status::Busy);
    assert(P::open(store, device, First) == Status::Busy);
    const auto operations = disk.operations;
    assert(P::commit(store, nullptr, 1) == Status::InvalidArgument);
    assert(P::commit(store, old_payload, P::MaxPayloadBytes + 1) == Status::CapacityExceeded);
    assert(disk.operations == operations);
    assert(P::commit(store, old_payload, sizeof(old_payload)) == Status::Ok);
    assert(store.sequence == 2 && store.active_slot == 1);
    assert(disk.operations - operations == 20);
    expect_payload(old_payload, sizeof(old_payload));
    power_cycle();
    assert(P::open(store, device, First) == Status::Ok);
    assert(store.sequence == 2 && store.active_slot == 1);
    expect_payload(old_payload, sizeof(old_payload));
    uint32_t transferred = 99;
    assert(P::read(store, P::MaxPayloadBytes, nullptr, 0, transferred) == Status::Ok);
    assert(transferred == 0);
    assert(P::read(store, P::MaxPayloadBytes + 1, output, 1, transferred) == Status::InvalidArgument);
    assert(transferred == 0);
    assert(B::detach(device, ops, &disk));
    assert(B::reattach(device, geometry, ops, &disk));
    assert(P::read(store, 0, output, 1, transferred) == Status::DeviceFailed);
    assert(transferred == 0);
    assert(P::commit(store, new_payload, 1) == Status::RecoveryRequired);
    assert(P::open(store, device, First) == Status::Ok);
    expect_payload(old_payload, sizeof(old_payload));
    P::close(store);
    assert(P::initialize_blank(store, device, First) == Status::Corrupt);
    assert(P::open(store, device, First) == Status::Ok);
    expect_payload(old_payload, sizeof(old_payload));
    std::puts("[PASS] Persistent initialization, exclusive ownership, bounds, reboot and media generation isolation");
}

static void test_failure_boundaries() {
    // Keep two valid commits so that target-slot invalidation is exercised
    // against actual previously committed metadata, not just a blank slot.
    assert(store.sequence == 2);
    const auto baseline = disk.durable;
    unsigned passed = 0;
    for (unsigned mode = 0; mode < 3; ++mode) {
        for (uint32_t boundary = 1; boundary <= 20; ++boundary) {
            P::close(store);
            disk.durable = baseline;
            power_cycle();
            assert(P::open(store, device, First) == Status::Ok);
            assert(store.sequence == 2);
            expect_payload(old_payload, sizeof(old_payload));
            disk.operations = 0;
            disk.fail_at = boundary;
            disk.fault_mode = mode;
            assert(P::commit(store, new_payload, sizeof(new_payload)) == Status::IoError);
            assert(store.failed && store.sequence == 2);
            assert(disk.operations == boundary);
            uint32_t transferred = 99;
            std::memset(output, 0xcc, sizeof(output));
            assert(P::read(store, 0, output, sizeof(output), transferred) == Status::RecoveryRequired);
            assert(transferred == 0);
            for (auto byte : output) assert(byte == 0xcc);
            assert(P::commit(store, old_payload, sizeof(old_payload)) == Status::RecoveryRequired);
            assert(disk.operations == boundary);

            // Simulate loss of volatile cached writes and a new attachment.
            power_cycle();
            assert(P::open(store, device, First) == Status::Ok);
            assert(disk.writes == 0 && disk.flushes == 0);
            if (store.sequence == 2) {
                expect_payload(old_payload, sizeof(old_payload));
            } else {
                assert(store.sequence == 3);
                // The new commit cannot be visible before header publication.
                assert(boundary >= 19);
                expect_payload(new_payload, sizeof(new_payload));
            }
            if (boundary <= 18) assert(store.sequence == 2);
            if (boundary == 20 && mode == 2) assert(store.sequence == 3);
            // Unrelated sectors and the previously active slot remain unchanged.
            const auto start = First * W::SectorBytes;
            const auto end = (First + P::RegionSectors) * W::SectorBytes;
            assert(std::memcmp(disk.durable.data(), baseline.data(), start) == 0);
            assert(std::memcmp(disk.durable.data() + end, baseline.data() + end, DiskBytes - end) == 0);
            const auto active = (First + P::SlotSectors) * W::SectorBytes;
            assert(std::memcmp(disk.durable.data() + active, baseline.data() + active,
                               P::SlotSectors * W::SectorBytes) == 0);
            ++passed;
        }
    }
    assert(passed == 60);
    P::close(store);
    disk.durable = baseline;
    power_cycle();
    assert(P::open(store, device, First) == Status::Ok);
    std::printf("[PASS] Persistent recovery at all 20 write/Flush boundaries across 3 failure models: %u/60\n", passed);
}

static void test_corruption() {
    assert(store.sequence == 2);
    const auto baseline = disk.durable;
    const auto first_header = First * W::SectorBytes;
    const auto second_header = (First + P::SlotSectors) * W::SectorBytes;
    P::close(store);

    // A corrupted newer header permits recovery of the older valid commit.
    disk.durable[second_header + 12] ^= 1;
    power_cycle();
    assert(P::open(store, device, First) == Status::Ok);
    assert(store.sequence == 1 && store.length == 0);
    expect_payload(old_payload, 0);
    assert(!disk.writes && !disk.flushes);
    P::close(store);

    // A corrupted newer payload also permits recovery of the older commit.
    disk.durable = baseline;
    disk.durable[second_header + W::SectorBytes + 123] ^= 1;
    power_cycle();
    assert(P::open(store, device, First) == Status::Ok);
    assert(store.sequence == 1 && store.length == 0);
    assert(!disk.writes && !disk.flushes);
    P::close(store);

    // Inability to read a candidate must never silently select an older one.
    disk.durable = baseline;
    power_cycle();
    disk.fail_read_lba = First + P::SlotSectors;
    assert(P::open(store, device, First) == Status::IoError);
    assert(!store.ready && !disk.writes && !disk.flushes);
    disk.fail_read_lba = First + P::SlotSectors + 1;
    assert(P::open(store, device, First) == Status::IoError);
    assert(!store.ready && !disk.writes && !disk.flushes);
    disk.fail_read_lba = UINT64_MAX;

    // Both copies invalid: report corruption and refuse initialization.
    disk.durable[first_header] ^= 1;
    disk.durable[second_header] ^= 1;
    power_cycle();
    assert(P::open(store, device, First) == Status::Corrupt);
    assert(P::initialize_blank(store, device, First) == Status::Corrupt);
    assert(!disk.writes && !disk.flushes);

    // Equal committed sequences are ambiguous even with valid CRCs.
    disk.durable = baseline;
    assert(P::encode_commit(disk.durable.data() + first_header,
                            {2, 0, P::crc32(old_payload, 0)}));
    power_cycle();
    assert(P::open(store, device, First) == Status::Corrupt);
    assert(!disk.writes && !disk.flushes);

    // Reject sequence wrap without issuing any write or Flush.
    disk.durable = baseline;
    assert(P::encode_commit(disk.durable.data() + second_header,
                            {UINT64_MAX, sizeof(old_payload), P::crc32(old_payload, sizeof(old_payload))}));
    power_cycle();
    assert(P::open(store, device, First) == Status::Ok);
    assert(store.sequence == UINT64_MAX);
    assert(P::commit(store, new_payload, sizeof(new_payload)) == Status::CapacityExceeded);
    assert(!disk.writes && !disk.flushes);
    expect_payload(old_payload, sizeof(old_payload));

    P::close(store);
    disk.durable = baseline;
    power_cycle();
    assert(P::open(store, device, First) == Status::Ok);
    std::puts("[PASS] Persistent corruption recovery, unreadable candidate rejection, ambiguous commit rejection and sequence exhaustion");
}

static void test_read_only_and_authorization() {
    P::close(store);
    const auto baseline = disk.durable;
    FakeDisk readonly_disk;
    readonly_disk.durable = baseline;
    readonly_disk.cached = baseline;
    const S::Geometry readonly_geometry{W::FixtureSectors, W::SectorBytes, 8, true, false};
    const auto readonly_id = B::register_device("persistent-ro", readonly_geometry, ops, &readonly_disk);
    assert(readonly_id != S::InvalidDevice);
    assert(P::open(store, readonly_id, First) == Status::Ok);
    expect_payload(old_payload, sizeof(old_payload));
    assert(P::commit(store, new_payload, sizeof(new_payload)) == Status::ReadOnly);
    P::close(store);
    assert(P::initialize_blank(store, readonly_id, First) == Status::ReadOnly);
    assert(!readonly_disk.writes && !readonly_disk.flushes);
    assert(readonly_disk.durable == baseline);

    FakeDisk unsigned_disk;
    const auto unsigned_id = B::register_device("persistent-unsigned", geometry, ops, &unsigned_disk);
    assert(unsigned_id != S::InvalidDevice);
    assert(P::open(store, unsigned_id, First) == Status::Unsupported);
    assert(P::initialize_blank(store, unsigned_id, First) == Status::Unsupported);
    assert(!unsigned_disk.writes && !unsigned_disk.flushes);

    FakeDisk noflush_disk;
    noflush_disk.cached = baseline;
    noflush_disk.durable = baseline;
    const S::Geometry noflush_geometry{W::FixtureSectors, W::SectorBytes, 8, false, false};
    const auto noflush_id = B::register_device("persistent-noflush", noflush_geometry, ops, &noflush_disk);
    assert(noflush_id != S::InvalidDevice);
    assert(P::open(store, noflush_id, First) == Status::Unsupported);
    assert(P::initialize_blank(store, noflush_id, First) == Status::Unsupported);
    assert(!noflush_disk.writes && !noflush_disk.flushes);

    assert(P::open(store, device, First) == Status::Ok);
    assert(P::commit(store, nullptr, 0) == Status::Ok);
    assert(store.sequence == 3 && store.length == 0);
    power_cycle();
    assert(P::open(store, device, First) == Status::Ok);
    assert(store.sequence == 3 && store.length == 0);
    expect_payload(old_payload, 0);
    P::close(store);
    std::puts("[PASS] Persistent read-only media, signature authorization, Flush requirement and empty payload persistence");
}

int main() {
    for (uint32_t i = 0; i < W::SectorBytes; ++i)
        disk.durable[W::SignatureSector * W::SectorBytes + i] = W::signature_byte(i);
    disk.cached = disk.durable;
    for (uint32_t i = 0; i < P::MaxPayloadBytes; ++i) {
        old_payload[i] = uint8_t(i * 29u + (i >> 8u) * 17u + 0x53u);
        new_payload[i] = uint8_t(old_payload[i] ^ 0xffu);
    }
    device = B::register_device("persistent-test", geometry, ops, &disk);
    assert(device != S::InvalidDevice);
    test_layout();
    test_basic();
    test_failure_boundaries();
    test_corruption();
    test_read_only_and_authorization();
    std::puts("[PASS] Persistent transaction store acceptance");
    return 0;
}
