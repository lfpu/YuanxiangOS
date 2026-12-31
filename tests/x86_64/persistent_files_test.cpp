#include "../../kernel/storage/persistent_files.h"

// Reuse the already validated volatile/durable disk and fault injection model.
// Keep the original transaction acceptance executable independently runnable.
#pragma push_macro("main")
#undef main
#define main persistent_store_test_main
#include "persistent_store_test.cpp"
#pragma pop_macro("main")

namespace F = S::PersistentFiles;
using FS = F::Status;

static F::Volume volume{};
static F::Volume competing{};
static const uint8_t config[] = {'p','o','r','t','=','2','2','\n'};
static const uint8_t updated[] = {'p','o','r','t','=','8','0','\n'};
static const uint8_t event[] = {'b','o','o','t','\n'};

static void restart_volume() {
    F::close(volume);
    F::close(competing);
    power_cycle();
    assert(F::open(volume, device, First) == FS::Ok);
    assert(disk.writes == 0 && disk.flushes == 0);
}

static void expect_file(const char* name, const void* expected, uint32_t length) {
    F::FileInfo info{};
    assert(F::stat(volume, name, info) == FS::Ok);
    assert(info.length == length && F::same_name(info.name, name));
    uint32_t bytes = 99;
    std::memset(output, 0xcc, sizeof(output));
    assert(F::read(volume, name, 0, output, sizeof(output), bytes) == FS::Ok);
    assert(bytes == length);
    if (length) assert(std::memcmp(output, expected, length) == 0);
    for (uint32_t i = length; i < sizeof(output); ++i) assert(output[i] == 0xcc);
}

static void test_directory_encoding() {
    uint8_t image[F::MaxImageBytes]{};
    F::Directory directory{};
    constexpr uint32_t start = F::data_offset(2);
    constexpr uint32_t total = start + sizeof(config);
    assert(F::encode_header(image, total, 2));
    std::memcpy(image + start, config, sizeof(config));
    assert(F::encode_entry(image, total, 2, 0, "config.ini", start, sizeof(config)));
    assert(F::encode_entry(image, total, 2, 1, "empty", total, 0));
    assert(F::decode(image, total, directory));
    assert(directory.count == 2);
    assert(F::find(directory, "config.ini") == 0);
    assert(F::find(directory, "empty") == 1);
    assert(F::find(directory, "missing") == -1);
    for (const auto* name : {"", ".", "..", "a/b", "a\\b", "a b", "a:b", "abcdefghijklmnopqrstuvwxyz123456"})
        assert(!F::valid_name(name));
    assert(F::valid_name("abcdefghijklmnopqrstuvwxyz12345"));
    assert(!F::valid_name(nullptr));
    for (uint32_t length = 0; length < total; ++length) {
        assert(!F::decode(image, length, directory));
        assert(directory.count == 0);
    }
    assert(!F::decode(image, total + 1, directory));
    for (uint32_t offset : {0u, 8u, 12u, 16u + 32u, 16u + 36u, 16u + 40u, 16u + 44u, start}) {
        image[offset] ^= 0x80;
        assert(!F::decode(image, total, directory));
        assert(directory.count == 0);
        image[offset] ^= 0x80;
    }
    // Duplicate names are rejected even when both records have valid CRCs.
    assert(F::encode_entry(image, total, 2, 1, "config.ini", total, 0));
    assert(!F::decode(image, total, directory));
    assert(F::encode_entry(image, total, 2, 1, "empty", total, 0));
    image[F::HeaderBytes + 20] = 'x';
    assert(!F::decode(image, total, directory));
    image[F::HeaderBytes + 20] = 0;
    assert(F::decode(image, total, directory));
    std::puts("[PASS] Persistent file layout, names, CRCs, duplicate names, truncation and canonical encoding");
}

static void test_file_operations() {
    assert(F::open(volume, device, First) == FS::Unformatted);
    assert(disk.operations == 0);
    assert(F::initialize_blank(volume, device, First) == FS::Ok);
    assert(volume.store.sequence == 2);
    assert(F::open(competing, device, First) == FS::Busy);
    assert(F::initialize_blank(competing, device, First) == FS::Busy);
    F::Capacity capacity{};
    assert(F::inspect_capacity(volume, capacity) == FS::Ok);
    assert(capacity.files == 0 && capacity.max_files == F::MaxFiles);
    assert(capacity.used_bytes == F::HeaderBytes);
    assert(capacity.free_bytes == F::MaxImageBytes - F::HeaderBytes);
    assert(capacity.max_bytes == F::MaxImageBytes);
    const auto initial_operations = disk.operations;
    assert(F::replace(volume, "../config", config, sizeof(config)) == FS::InvalidArgument);
    assert(F::replace(volume, "config.ini", nullptr, 1) == FS::InvalidArgument);
    assert(F::append(volume, "missing", event, sizeof(event)) == FS::NotFound);
    assert(F::remove(volume, "missing") == FS::NotFound);
    assert(disk.operations == initial_operations);
    assert(F::replace(volume, "config.ini", config, sizeof(config)) == FS::Ok);
    assert(F::replace(volume, "system.log", event, sizeof(event)) == FS::Ok);
    assert(F::replace(volume, "empty", nullptr, 0) == FS::Ok);
    expect_file("config.ini", config, sizeof(config));
    expect_file("system.log", event, sizeof(event));
    expect_file("empty", nullptr, 0);
    F::FileInfo info{};
    bool present = false;
    assert(F::list(volume, 0, info, present) == FS::Ok && present);
    assert(F::same_name(info.name, "config.ini"));
    assert(F::list(volume, 2, info, present) == FS::Ok && present);
    assert(F::same_name(info.name, "empty"));
    assert(F::list(volume, 3, info, present) == FS::Ok && !present);
    assert(info.name[0] == 0 && info.length == 0);
    assert(F::stat(volume, "CONFIG.INI", info) == FS::NotFound);
    uint32_t transferred = 99;
    assert(F::read(volume, "config.ini", 5, output, 2, transferred) == FS::Ok);
    assert(transferred == 2 && output[0] == '2' && output[1] == '2');
    assert(F::read(volume, "config.ini", sizeof(config), nullptr, 0, transferred) == FS::Ok);
    assert(transferred == 0);
    assert(F::read(volume, "config.ini", sizeof(config) + 1, output, 1, transferred) == FS::InvalidArgument);
    assert(transferred == 0);
    assert(F::replace(volume, "config.ini", updated, sizeof(updated)) == FS::Ok);
    assert(F::append(volume, "system.log", event, sizeof(event)) == FS::Ok);
    const uint8_t combined[] = {'b','o','o','t','\n','b','o','o','t','\n'};
    expect_file("system.log", combined, sizeof(combined));
    const auto operations = disk.operations;
    assert(F::append(volume, "system.log", nullptr, 0) == FS::Ok);
    assert(disk.operations == operations);
    assert(F::remove(volume, "empty") == FS::Ok);
    assert(F::stat(volume, "empty", info) == FS::NotFound);
    restart_volume();
    expect_file("config.ini", updated, sizeof(updated));
    expect_file("system.log", combined, sizeof(combined));
    assert(F::stat(volume, "empty", info) == FS::NotFound);
    F::close(volume);
    const auto baseline = disk.durable;
    assert(F::initialize_blank(volume, device, First) == FS::Busy);
    assert(disk.operations == 0 && disk.durable == baseline);
    assert(F::open(volume, device, First) == FS::Ok);
    std::puts("[PASS] Persistent files initialization, exclusive ownership, CRUD, append, EOF, enumeration and restart");
}

static void test_capacity() {
    assert(F::remove(volume, "config.ini") == FS::Ok);
    assert(F::remove(volume, "system.log") == FS::Ok);
    for (uint32_t i = 0; i < F::MaxFiles; ++i) {
        char name[] = {'f', static_cast<char>('A' + i), 0};
        assert(F::replace(volume, name, nullptr, 0) == FS::Ok);
    }
    F::Capacity capacity{};
    assert(F::inspect_capacity(volume, capacity) == FS::Ok);
    assert(capacity.files == F::MaxFiles);
    assert(capacity.used_bytes == F::data_offset(F::MaxFiles));
    const auto operations = disk.operations;
    assert(F::replace(volume, "overflow", nullptr, 0) == FS::CapacityExceeded);
    assert(F::replace(volume, "fA", old_payload, capacity.free_bytes + 1) == FS::CapacityExceeded);
    assert(disk.operations == operations);
    assert(F::replace(volume, "fA", old_payload, capacity.free_bytes) == FS::Ok);
    const uint32_t full_length = capacity.free_bytes;
    assert(F::inspect_capacity(volume, capacity) == FS::Ok && capacity.free_bytes == 0);
    const auto full_operations = disk.operations;
    assert(F::append(volume, "fA", event, sizeof(event)) == FS::CapacityExceeded);
    assert(F::replace(volume, "fB", event, sizeof(event)) == FS::CapacityExceeded);
    assert(disk.operations == full_operations);
    expect_file("fA", old_payload, full_length);
    assert(F::remove(volume, "fB") == FS::Ok);
    assert(F::inspect_capacity(volume, capacity) == FS::Ok && capacity.free_bytes == F::EntryBytes);
    assert(F::append(volume, "fA", event, sizeof(event)) == FS::Ok);
    restart_volume();
    F::FileInfo info{};
    assert(F::stat(volume, "fA", info) == FS::Ok && info.length == full_length + sizeof(event));
    uint32_t transferred = 0;
    assert(F::read(volume, "fA", full_length, output, sizeof(output), transferred) == FS::Ok);
    assert(transferred == sizeof(event) && std::memcmp(output, event, sizeof(event)) == 0);
    for (uint32_t i = 0; i < F::MaxFiles; ++i) {
        if (i == 1) continue;
        char name[] = {'f', static_cast<char>('A' + i), 0};
        assert(F::remove(volume, name) == FS::Ok);
    }
    assert(F::replace(volume, "maximum", old_payload, F::MaxFileBytes) == FS::Ok);
    expect_file("maximum", old_payload, F::MaxFileBytes);
    assert(F::inspect_capacity(volume, capacity) == FS::Ok && capacity.free_bytes == 0);
    assert(F::remove(volume, "maximum") == FS::Ok);
    assert(F::inspect_capacity(volume, capacity) == FS::Ok && capacity.files == 0);
    assert(capacity.used_bytes == F::HeaderBytes);
    assert(F::replace(volume, "config.ini", config, sizeof(config)) == FS::Ok);
    assert(F::replace(volume, "system.log", event, sizeof(event)) == FS::Ok);
    std::puts("[PASS] Persistent files 16-entry limit, exact byte capacity, overflow rejection and space reclamation");
}

static void test_generation() {
    assert(B::detach(device, ops, &disk));
    assert(B::reattach(device, geometry, ops, &disk));
    F::FileInfo info{};
    assert(F::stat(volume, "config.ini", info) == FS::DeviceFailed);
    assert(info.length == 0 && info.name[0] == 0);
    const auto operations = disk.operations;
    uint32_t transferred = 99;
    assert(F::read(volume, "config.ini", 0, output, sizeof(output), transferred) == FS::RecoveryRequired);
    assert(transferred == 0);
    assert(F::replace(volume, "config.ini", updated, sizeof(updated)) == FS::RecoveryRequired);
    assert(disk.operations == operations);
    assert(F::open(volume, device, First) == FS::Ok);
    expect_file("config.ini", config, sizeof(config));
    expect_file("system.log", event, sizeof(event));
    std::puts("[PASS] Persistent files stale generation rejection and explicit reopen");
}

static void test_file_failure_boundaries() {
    const auto baseline = disk.durable;
    const auto sequence = volume.store.sequence;
    const auto active_slot = volume.store.active_slot;
    unsigned passed = 0;
    // Exercise replacement, append and deletion independently at every
    // write/Flush boundary using all three existing failure models.
    for (unsigned mutation = 0; mutation < 3; ++mutation) {
        for (unsigned mode = 0; mode < 3; ++mode) {
            for (uint32_t boundary = 1; boundary <= 20; ++boundary) {
                F::close(volume);
                disk.durable = baseline;
                restart_volume();
                assert(volume.store.sequence == sequence);
                expect_file("config.ini", config, sizeof(config));
                expect_file("system.log", event, sizeof(event));
                disk.fail_at = boundary;
                disk.fault_mode = mode;
                FS result;
                if (mutation == 0)
                    result = F::replace(volume, "config.ini", updated, sizeof(updated));
                else if (mutation == 1)
                    result = F::append(volume, "system.log", event, sizeof(event));
                else
                    result = F::remove(volume, "config.ini");
                assert(result == FS::IoError);
                assert(volume.failed && volume.store.failed);
                assert(volume.store.sequence == sequence);
                assert(disk.operations == boundary);
                F::FileInfo info{};
                F::Capacity capacity{};
                bool present = true;
                uint32_t transferred = 99;
                std::memset(output, 0xcc, sizeof(output));
                assert(F::stat(volume, "config.ini", info) == FS::RecoveryRequired);
                assert(F::list(volume, 0, info, present) == FS::RecoveryRequired && !present);
                assert(F::inspect_capacity(volume, capacity) == FS::RecoveryRequired);
                assert(F::read(volume, "config.ini", 0, output, sizeof(output), transferred) == FS::RecoveryRequired);
                assert(transferred == 0);
                for (auto byte : output) assert(byte == 0xcc);
                assert(F::replace(volume, "config.ini", config, sizeof(config)) == FS::RecoveryRequired);
                assert(disk.operations == boundary);
                restart_volume();
                const bool committed = volume.store.sequence == sequence + 1;
                assert(committed || volume.store.sequence == sequence);
                if (boundary <= 18) assert(!committed);
                if (boundary == 20 && mode == 2) assert(committed);
                if (mutation == 0 && committed)
                    expect_file("config.ini", updated, sizeof(updated));
                else if (mutation == 2 && committed)
                    assert(F::stat(volume, "config.ini", info) == FS::NotFound);
                else
                    expect_file("config.ini", config, sizeof(config));
                const uint8_t combined[] = {'b','o','o','t','\n','b','o','o','t','\n'};
                if (mutation == 1 && committed)
                    expect_file("system.log", combined, sizeof(combined));
                else
                    expect_file("system.log", event, sizeof(event));
                const auto start = First * W::SectorBytes;
                const auto end = (First + P::RegionSectors) * W::SectorBytes;
                const auto active = start + active_slot * P::SlotSectors * W::SectorBytes;
                assert(std::memcmp(disk.durable.data(), baseline.data(), start) == 0);
                assert(std::memcmp(disk.durable.data() + end, baseline.data() + end, DiskBytes - end) == 0);
                assert(std::memcmp(disk.durable.data() + active, baseline.data() + active,
                                   P::SlotSectors * W::SectorBytes) == 0);
                ++passed;
            }
        }
    }
    assert(passed == 180);
    F::close(volume);
    disk.durable = baseline;
    restart_volume();
    std::printf("[PASS] Persistent file atomic replace/append/remove recovery: %u/180\n", passed);
}

static void test_file_corruption_and_policy() {
    F::close(volume);
    const auto baseline = disk.durable;
    // A transaction with a valid outer CRC but invalid inner directory must
    // not be accepted or automatically reformatted by the file layer.
    assert(P::open(store, device, First) == Status::Ok);
    uint8_t malformed[F::HeaderBytes]{};
    assert(F::encode_empty(malformed, sizeof(malformed)));
    P::put32(malformed + 8, F::Version + 1);
    assert(P::commit(store, malformed, sizeof(malformed)) == Status::Ok);
    power_cycle();
    const auto corrupted = disk.durable;
    assert(F::open(volume, device, First) == FS::Corrupt);
    assert(F::initialize_blank(volume, device, First) == FS::Corrupt);
    assert(disk.operations == 0 && disk.durable == corrupted);
    disk.durable = baseline;
    restart_volume();
    expect_file("config.ini", config, sizeof(config));
    F::close(volume);

    FakeDisk readonly_disk;
    readonly_disk.durable = readonly_disk.cached = baseline;
    const S::Geometry readonly_geometry{W::FixtureSectors, W::SectorBytes, 8, true, false};
    const auto readonly_id = B::register_device("files-ro", readonly_geometry, ops, &readonly_disk);
    assert(readonly_id != S::InvalidDevice);
    assert(F::open(volume, readonly_id, First) == FS::Ok);
    expect_file("config.ini", config, sizeof(config));
    assert(F::replace(volume, "config.ini", updated, sizeof(updated)) == FS::ReadOnly);
    assert(F::append(volume, "system.log", event, sizeof(event)) == FS::ReadOnly);
    assert(F::remove(volume, "config.ini") == FS::ReadOnly);
    F::close(volume);
    assert(readonly_disk.operations == 0 && readonly_disk.durable == baseline);
    assert(B::detach(readonly_id, ops, &readonly_disk));

    FakeDisk unsigned_disk;
    const auto unsigned_id = B::register_device("files-unsigned", geometry, ops, &unsigned_disk);
    assert(unsigned_id != S::InvalidDevice);
    assert(F::open(volume, unsigned_id, First) == FS::Unsupported);
    assert(F::initialize_blank(volume, unsigned_id, First) == FS::Unsupported);
    assert(unsigned_disk.operations == 0);
    assert(B::detach(unsigned_id, ops, &unsigned_disk));

    FakeDisk noflush_disk;
    noflush_disk.durable = noflush_disk.cached = baseline;
    const S::Geometry noflush_geometry{W::FixtureSectors, W::SectorBytes, 8, false, false};
    const auto noflush_id = B::register_device("files-noflush", noflush_geometry, ops, &noflush_disk);
    assert(noflush_id != S::InvalidDevice);
    assert(F::open(volume, noflush_id, First) == FS::Unsupported);
    assert(F::initialize_blank(volume, noflush_id, First) == FS::Unsupported);
    assert(noflush_disk.operations == 0 && noflush_disk.durable == baseline);
    assert(B::detach(noflush_id, ops, &noflush_disk));
    std::puts("[PASS] Persistent files invalid directory rejection, read-only media, signature and Flush policy");
}

int main() {
    for (uint32_t i = 0; i < W::SectorBytes; ++i)
        disk.durable[W::SignatureSector * W::SectorBytes + i] = W::signature_byte(i);
    disk.cached = disk.durable;
    for (uint32_t i = 0; i < sizeof(old_payload); ++i)
        old_payload[i] = static_cast<uint8_t>(i * 29u + 0x53u);
    device = B::register_device("persistent-files-test", geometry, ops, &disk);
    assert(device != S::InvalidDevice);
    test_directory_encoding();
    test_file_operations();
    test_capacity();
    test_generation();
    test_file_failure_boundaries();
    test_file_corruption_and_policy();
    F::close(volume);
    std::puts("[PASS] Persistent file layer acceptance");
    return 0;
}
