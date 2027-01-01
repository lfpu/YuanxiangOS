#include "../../kernel/storage/fat32.h"
#include "../../kernel/storage/storage_manager.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace F = YuanxiangOS::Storage::Fat32;
namespace S = YuanxiangOS::Storage;
namespace B = S::BlockDevice;
namespace P = S::PartitionTable;
namespace V = YuanxiangOS::Vfs;
using V::Result;

constexpr uint32_t PartitionStart = 2048;
constexpr uint32_t TotalSectors = 70000;
constexpr uint32_t DiskSectors = PartitionStart + TotalSectors + 16;
constexpr uint32_t Reserved = 32;
constexpr uint32_t FatSectors = 600;
constexpr uint32_t DataStart = Reserved + 2 * FatSectors;

struct FakeDisk {
    std::vector<uint8_t> data = std::vector<uint8_t>(uint64_t(DiskSectors) * 512, 0);
    bool online = true;
    uint64_t fail_lba = UINT64_MAX;
    unsigned reads = 0;
    unsigned writes = 0;
    unsigned flushes = 0;
};

static void put16(uint8_t* data, uint16_t value) {
    data[0] = uint8_t(value);
    data[1] = uint8_t(value >> 8);
}
static void put32(uint8_t* data, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) data[i] = uint8_t(value >> (i * 8));
}
static uint8_t* sector(FakeDisk& disk, uint32_t relative) {
    return disk.data.data() + uint64_t(PartitionStart + relative) * 512;
}
static uint8_t* cluster(FakeDisk& disk, uint32_t number) {
    return sector(disk, DataStart + number - 2);
}
static void fat(FakeDisk& disk, uint32_t number, uint32_t next) {
    for (uint32_t copy = 0; copy < 2; ++copy)
        put32(sector(disk, Reserved + copy * FatSectors) + number * 4, next);
}
static void entry(uint8_t* data, const char* name, uint8_t attr, uint32_t first, uint32_t size) {
    std::memset(data, 0, 32);
    std::memcpy(data, name, 11);
    data[11] = attr;
    put16(data + 20, uint16_t(first >> 16));
    put16(data + 26, uint16_t(first));
    put32(data + 28, size);
}
static uint8_t pattern(uint32_t offset) {
    return uint8_t(offset * 29u + (offset >> 8u) * 17u + 0x53u);
}
static void prepare(FakeDisk& disk) {
    auto* mbr = disk.data.data();
    mbr[510] = 0x55; mbr[511] = 0xaa;
    mbr[446 + 4] = 0x0c;
    put32(mbr + 446 + 8, PartitionStart);
    put32(mbr + 446 + 12, TotalSectors);
    auto* boot = sector(disk, 0);
    boot[0] = 0xeb; boot[1] = 0x58; boot[2] = 0x90;
    put16(boot + 11, 512);
    boot[13] = 1;
    put16(boot + 14, Reserved);
    boot[16] = 2;
    boot[21] = 0xf8;
    put32(boot + 28, PartitionStart);
    put32(boot + 32, TotalSectors);
    put32(boot + 36, FatSectors);
    put32(boot + 44, 2);
    boot[510] = 0x55; boot[511] = 0xaa;
    fat(disk, 0, 0x0ffffff8);
    fat(disk, 1, 0x0fffffff);
    fat(disk, 2, 0x0fffffff);
    fat(disk, 3, 0x0fffffff);
    fat(disk, 4, 7);
    fat(disk, 7, 9);
    fat(disk, 9, 0x0fffffff);
    auto* root = cluster(disk, 2);
    entry(root, "YUANXIANGOS    ", 0x08, 0, 0);
    entry(root + 32, "DELETED TXT", 0x20, 0, 0);
    root[32] = 0xe5;
    entry(root + 64, "DATA       ", 0x10, 3, 0);
    entry(root + 96, "EMPTY   TXT", 0x20, 0, 0);
    entry(root + 128, "ZERO    BIN", 0x20, 0, 0);
    entry(cluster(disk, 3), "PAYLOAD BIN", 0x20, 4, 1300);
    const uint32_t chain[] = {4, 7, 9};
    for (uint32_t i = 0; i < 1300; ++i)
        cluster(disk, chain[i / 512])[i % 512] = pattern(i);
}

static bool ready(void* context) {
    return static_cast<FakeDisk*>(context)->online;
}
static S::Result read_disk(void* context, uint64_t lba, uint32_t count, void* destination) {
    auto& disk = *static_cast<FakeDisk*>(context);
    ++disk.reads;
    assert(lba < DiskSectors && count <= DiskSectors - lba);
    if (!disk.online) return S::Result::DeviceFailed;
    if (disk.fail_lba >= lba && disk.fail_lba - lba < count) return S::Result::IoError;
    std::memcpy(destination, disk.data.data() + lba * 512, count * 512);
    return S::Result::Ok;
}
static S::Result write_disk(void* context, uint64_t, uint32_t, const void*) {
    ++static_cast<FakeDisk*>(context)->writes;
    return S::Result::IoError;
}
static S::Result flush_disk(void* context) {
    ++static_cast<FakeDisk*>(context)->flushes;
    return S::Result::IoError;
}

static Result root_lookup(void*, const char* path, V::NodeId& node, V::NodeInfo& info) {
    info = {};
    node = 0;
    if (std::strcmp(path, "/") == 0) {
        node = 1;
        std::strcpy(info.name, "/");
    } else if (std::strcmp(path, "/disk") == 0) {
        node = 2;
        std::strcpy(info.name, "disk");
    } else if (std::strcmp(path, "/disk2") == 0) {
        node = 3;
        std::strcpy(info.name, "disk2");
    } else if (std::strcmp(path, "/disk3") == 0) {
        node = 4;
        std::strcpy(info.name, "disk3");
    } else return Result::NotFound;
    info.directory = true;
    return Result::Ok;
}
static Result root_list(void*, V::NodeId node, uint32_t index, V::NodeInfo& info, bool& present) {
    info = {};
    present = node == 1 && index == 0;
    if (present) {
        std::strcpy(info.name, "disk");
        info.directory = true;
    }
    return Result::Ok;
}
static Result root_read(void*, V::NodeId, uint64_t, void*, uint32_t, uint32_t& bytes) {
    bytes = 0;
    return Result::IsDirectory;
}

int main() {
    FakeDisk disk;
    prepare(disk);
    const auto original = disk.data;
    const S::Operations ops{ready, read_disk, write_disk, flush_disk};
    const S::Geometry geometry{DiskSectors, 512, 8, true, false};
    const auto device = B::register_device("fat32-test", geometry, ops, &disk);
    assert(device != S::InvalidDevice);
    P::Table table{};
    S::Result io = S::Result::Ok;
    assert(P::scan(device, table, io) == P::ScanResult::Ok);
    assert(table.count == 1 && table.entries[0].index == 1);
    F::Layout layout{};
    assert(F::parse_layout(sector(disk, 0), 512, TotalSectors, layout) == F::LayoutResult::Ok);
    assert(layout.data_start == DataStart && layout.root_cluster == 2);
    assert(layout.cluster_count == TotalSectors - DataStart);
    uint64_t lba = 0;
    assert(F::cluster_sector(layout, 2, lba) && lba == DataStart);
    assert(!F::cluster_sector(layout, 1, lba));
    assert(!F::cluster_sector(layout, F::BadCluster, lba));
    assert(!F::cluster_sector(layout, layout.cluster_count + 2, lba));
    F::Volume volume{};
    assert(F::initialize(volume, table, 1) == Result::Ok);
    V::MountId root_id = 0;
    const V::Operations root_ops{root_lookup, root_list, root_read};
    assert(V::mount("/", root_ops, nullptr, root_id) == Result::Ok);
    assert(F::mount(volume, "/disk") == Result::Ok);
    assert(F::initialize(volume, table, 1) == Result::Busy);
    assert(F::mount(volume, "/disk") == Result::Busy);
    V::NodeInfo info{};
    bool present = false;
    assert(V::stat("/disk", info) == Result::Ok && info.directory);
    const char* names[] = {"DATA", "EMPTY.TXT", "ZERO.BIN"};
    for (uint32_t i = 0; i < 3; ++i) {
        assert(V::list("/disk", i, info, present) == Result::Ok && present);
        assert(std::strcmp(info.name, names[i]) == 0);
    }
    assert(V::list("/disk", 3, info, present) == Result::Ok && !present);
    assert(V::stat("/disk/data/payload.bin", info) == Result::Ok);
    assert(!info.directory && info.size == 1300);
    assert(V::stat("/disk/missing", info) == Result::NotFound);
    assert(V::stat("/disk/EMPTY.TXT/child", info) == Result::NotDirectory);

    uint8_t buffer[4096]{};
    uint32_t transferred = 0;
    V::FileHandle handle = 0;
    assert(V::open("/disk/DATA/PAYLOAD.BIN", handle) == Result::Ok);
    assert(F::unmount(volume) == Result::Busy);
    assert(V::read(handle, buffer, 1300, transferred) == Result::Ok && transferred == 1300);
    for (uint32_t i = 0; i < transferred; ++i) assert(buffer[i] == pattern(i));
    assert(V::read(handle, buffer, 1, transferred) == Result::Ok && transferred == 0);
    assert(V::seek(handle, 500) == Result::Ok);
    std::memset(buffer, 0xcc, sizeof(buffer));
    assert(V::read(handle, buffer, 600, transferred) == Result::Ok && transferred == 600);
    for (uint32_t i = 0; i < transferred; ++i) assert(buffer[i] == pattern(500 + i));
    for (uint32_t i = transferred; i < sizeof(buffer); ++i) assert(buffer[i] == 0xcc);
    assert(V::read_at(handle, 1299, buffer, sizeof(buffer), transferred) == Result::Ok && transferred == 1);
    assert(buffer[0] == pattern(1299));
    assert(V::seek(handle, 1301) == Result::InvalidArgument);
    assert(V::close(handle) == Result::Ok);
    assert(V::read_path("/disk/EMPTY.TXT", 0, buffer, 10, transferred) == Result::Ok && transferred == 0);
    V::NodeId empty_id = 0, zero_id = 0;
    assert(F::operations().lookup(&volume, "/EMPTY.TXT", empty_id, info) == Result::Ok);
    assert(F::operations().lookup(&volume, "/ZERO.BIN", zero_id, info) == Result::Ok);
    assert(empty_id != zero_id);
    assert(F::unmount(volume) == Result::Ok);
    assert(V::stat("/disk/DATA", info) == Result::NotFound);
    assert(disk.data == original && disk.writes == 0 && disk.flushes == 0);
    std::puts("[PASS] FAT32 nested directory, fragmented file, EOF, mount lifecycle and read-only media");

    // Reject corrupt chains without modifying the caller's output buffer.
    const uint32_t corrupt_values[] = {0, 1, F::BadCluster, F::ReservedCluster, 4, 0x0fffffffu, 70000};
    for (const auto value : corrupt_values) {
        fat(disk, 7, value);
        assert(F::initialize(volume, table, 1) == Result::Ok);
        assert(F::mount(volume, "/disk") == Result::Ok);
        std::memset(buffer, 0xcc, sizeof(buffer));
        assert(V::read_path("/disk/DATA/PAYLOAD.BIN", 0, buffer, 1300, transferred) == Result::IoError);
        assert(transferred == 0);
        for (auto byte : buffer) assert(byte == 0xcc);
        assert(F::unmount(volume) == Result::Ok);
    }
    fat(disk, 7, 9);
    put32(sector(disk, Reserved + FatSectors) + 7 * 4, 8);
    assert(F::initialize(volume, table, 1) == Result::Ok);
    assert(F::mount(volume, "/disk") == Result::Ok);
    assert(V::read_path("/disk/DATA/PAYLOAD.BIN", 0, buffer, 1300, transferred) == Result::IoError);
    assert(transferred == 0);
    assert(F::unmount(volume) == Result::Ok);
    fat(disk, 7, 9);
    std::puts("[PASS] FAT32 invalid cluster, cyclic chain, premature EOF and FAT mirror mismatch rejection");

    assert(F::initialize(volume, table, 1) == Result::Ok);
    assert(F::mount(volume, "/disk") == Result::Ok);
    disk.fail_lba = PartitionStart + DataStart + 7 - 2;
    std::memset(buffer, 0xcc, sizeof(buffer));
    assert(V::read_path("/disk/DATA/PAYLOAD.BIN", 0, buffer, 1300, transferred) == Result::IoError);
    assert(transferred == 0 && volume.failed);
    for (auto byte : buffer) assert(byte == 0xcc);
    disk.fail_lba = UINT64_MAX;
    assert(V::stat("/disk/DATA", info) == Result::DeviceFailed);
    assert(F::unmount(volume) == Result::Ok);
    assert(F::initialize(volume, table, 1) == Result::Ok);
    assert(F::mount(volume, "/disk") == Result::Ok);
    disk.online = false;
    assert(V::stat("/disk/DATA", info) == Result::DeviceFailed);
    disk.online = true;
    assert(V::stat("/disk/DATA", info) == Result::DeviceFailed);
    assert(F::unmount(volume) == Result::Ok);

    // A stop/rebind occurring entirely between filesystem requests must
    // invalidate every old partition snapshot and cached file handle.
    assert(F::initialize(volume, table, 1) == Result::Ok);
    assert(F::mount(volume, "/disk") == Result::Ok);
    V::FileHandle stale = 0, empty = 0;
    assert(V::open("/disk/DATA/PAYLOAD.BIN", stale) == Result::Ok);
    assert(V::open("/disk/EMPTY.TXT", empty) == Result::Ok);
    assert(V::seek(stale, 1300) == Result::Ok);
    const auto generation = table.generation;
    assert(generation != S::InvalidGeneration);
    assert(B::detach(device, ops, &disk));
    assert(!P::media_current(table));
    assert(B::reattach(device, geometry, ops, &disk));
    assert(!P::media_current(table));
    const auto previous_reads = disk.reads;
    std::memset(buffer, 0xcc, sizeof(buffer));
    assert(P::read(table, 1, 0, 1, buffer, sizeof(buffer)) == S::Result::DeviceFailed);
    assert(V::read(stale, buffer, 1, transferred) == Result::DeviceFailed && transferred == 0);
    assert(V::read_at(stale, 0, buffer, 0, transferred) == Result::DeviceFailed && transferred == 0);
    assert(V::read(empty, buffer, 1, transferred) == Result::DeviceFailed && transferred == 0);
    assert(V::seek(stale, 0) == Result::DeviceFailed);
    assert(V::stat("/disk", info) == Result::DeviceFailed);
    assert(V::list("/disk", 0, info, present) == Result::DeviceFailed && !present);
    V::FileHandle rejected = 0;
    assert(V::open("/disk/DATA/PAYLOAD.BIN", rejected) == Result::DeviceFailed && !rejected);
    assert(disk.reads == previous_reads);
    for (auto byte : buffer) assert(byte == 0xcc);
    assert(F::unmount(volume) == Result::Busy);
    assert(V::close(stale) == Result::Ok);
    assert(V::close(empty) == Result::Ok);
    assert(F::unmount(volume) == Result::Ok);
    assert(F::initialize(volume, table, 1) == Result::DeviceFailed);
    assert(P::scan(device, table, io) == P::ScanResult::Ok);
    assert(table.generation != generation && P::media_current(table));
    assert(F::initialize(volume, table, 1) == Result::Ok);
    assert(F::mount(volume, "/disk") == Result::Ok);
    V::FileHandle fresh = 0;
    assert(V::open("/disk/DATA/PAYLOAD.BIN", fresh) == Result::Ok);
    assert(fresh != stale && fresh != empty);
    assert(V::read(stale, buffer, 1, transferred) == Result::InvalidHandle);
    assert(V::read(fresh, buffer, 1300, transferred) == Result::Ok && transferred == 1300);
    for (uint32_t i = 0; i < transferred; ++i) assert(buffer[i] == pattern(i));
    assert(V::close(fresh) == Result::Ok);
    assert(F::unmount(volume) == Result::Ok);
    std::puts("[PASS] FAT32 attachment generation, cached metadata and EOF isolation, stale handle rejection and fresh remount");

    auto* boot = sector(disk, 0);
    boot[510] = 0;
    assert(F::initialize(volume, table, 1) == Result::IoError);
    boot[510] = 0x55;
    put16(boot + 11, 4096);
    assert(F::initialize(volume, table, 1) == Result::Unsupported);
    put16(boot + 11, 512);
    boot[13] = 3;
    assert(F::initialize(volume, table, 1) == Result::Unsupported);
    boot[13] = 1;
    put32(boot + 32, TotalSectors + 1);
    assert(F::initialize(volume, table, 1) == Result::IoError);
    put32(boot + 32, TotalSectors);
    put32(boot + 44, 1);
    assert(F::initialize(volume, table, 1) == Result::IoError);
    put32(boot + 44, 2);
    put32(boot + 36, 1);
    assert(F::initialize(volume, table, 1) == Result::IoError);
    put32(boot + 36, FatSectors);
    assert(F::initialize(volume, table, 99) == Result::InvalidArgument);
    assert(F::initialize(volume, table, 1) == Result::Ok);
    assert(disk.data == original);
    assert(disk.writes == 0 && disk.flushes == 0);
    std::puts("[PASS] FAT32 BPB validation, I/O failure isolation and unchanged disk content");

    namespace M = S::StorageManager;
    const auto baseline_mounts = V::mount_count();
    M::VolumeId managed = 0, rejected_volume = 0;
    M::VolumeInfo managed_info{};
    assert(M::count() == 0);
    assert(M::mount_fat32(device, 1, "/", rejected_volume) == Result::InvalidArgument);
    assert(M::mount_fat32(device, 99, "/disk", rejected_volume) == Result::InvalidArgument);
    assert(M::mount_fat32(device, 1, "/missing", rejected_volume) == Result::NotFound);
    assert(!rejected_volume && M::count() == 0 && V::mount_count() == baseline_mounts);
    assert(M::mount_fat32(device, 1, "/disk", managed) == Result::Ok);
    assert(managed != M::InvalidVolume && M::count() == 1);
    assert(M::inspect(managed, managed_info));
    assert(managed_info.state == M::State::Mounted && managed_info.device == device);
    assert(managed_info.partition_index == 1 && managed_info.open_files == 0);
    assert(std::strcmp(managed_info.path, "/disk") == 0);
    assert(M::enumerate(0, managed_info) && managed_info.id == managed);
    assert(!M::enumerate(1, managed_info));
    assert(M::mount_fat32(device, 1, "/disk", rejected_volume) == Result::Busy);
    assert(!rejected_volume && M::count() == 1);
    V::FileHandle managed_file = 0;
    assert(V::open("/disk/DATA/PAYLOAD.BIN", managed_file) == Result::Ok);
    assert(M::inspect(managed, managed_info) && managed_info.open_files == 1);
    assert(M::unmount(managed) == Result::Busy);
    assert(B::detach(device, ops, &disk));
    M::refresh();
    assert(M::inspect(managed, managed_info) && managed_info.state == M::State::Failed);
    const auto old_generation = managed_info.generation;
    assert(B::reattach(device, geometry, ops, &disk));
    M::refresh();
    assert(M::inspect(managed, managed_info) && managed_info.state == M::State::Failed);
    assert(managed_info.generation == old_generation && managed_info.open_files == 1);
    assert(M::mount_fat32(device, 1, "/disk", rejected_volume) == Result::Busy);
    assert(V::read(managed_file, buffer, 1, transferred) == Result::DeviceFailed && transferred == 0);
    assert(M::unmount(managed) == Result::Busy);
    assert(V::close(managed_file) == Result::Ok);
    assert(M::unmount(managed) == Result::Ok);
    assert(!M::inspect(managed, managed_info));
    assert(M::unmount(managed) == Result::InvalidHandle);
    assert(M::count() == 0 && V::mount_count() == baseline_mounts);
    M::VolumeId replacement = 0;
    assert(M::mount_fat32(device, 1, "/disk", replacement) == Result::Ok);
    assert(replacement != managed);
    assert(M::inspect(replacement, managed_info) && managed_info.generation != old_generation);
    assert(managed_info.state == M::State::Mounted);
    assert(V::read(managed_file, buffer, 1, transferred) == Result::InvalidHandle);
    assert(V::read_path("/disk/DATA/PAYLOAD.BIN", 0, buffer, 1300, transferred) == Result::Ok);
    assert(transferred == 1300);
    for (uint32_t i = 0; i < transferred; ++i) assert(buffer[i] == pattern(i));
    assert(M::unmount(replacement) == Result::Ok);
    assert(M::count() == 0 && V::mount_count() == baseline_mounts);
    for (unsigned cycle = 0; cycle < 32; ++cycle) {
        const auto previous = replacement;
        assert(M::mount_fat32(device, 1, "/disk", replacement) == Result::Ok);
        assert(replacement != previous);
        assert(M::unmount(replacement) == Result::Ok);
        assert(M::count() == 0 && V::mount_count() == baseline_mounts);
    }
    assert(disk.data == original && disk.writes == 0 && disk.flushes == 0);
    std::puts("[PASS] Storage Manager ownership, mount rollback, failed mount retention, stale volume rejection and 32 mount cycles");

    // Independent media must not share a partition snapshot or backend state.
    FakeDisk disk2, disk3;
    prepare(disk2);
    prepare(disk3);
    const auto device2 = B::register_device("fat32-test2", geometry, ops, &disk2);
    const auto device3 = B::register_device("fat32-test3", geometry, ops, &disk3);
    assert(device2 != S::InvalidDevice && device3 != S::InvalidDevice);
    assert(M::MaxVolumes == 2);
    M::VolumeId first = 0, second = 0, third = 0;
    assert(M::mount_fat32(device, 1, "/disk", first) == Result::Ok);
    assert(M::mount_fat32(device2, 1, "/disk", rejected_volume) == Result::Busy);
    assert(!rejected_volume && M::count() == 1);
    assert(M::mount_fat32(device2, 1, "/disk2", second) == Result::Ok);
    assert(first != second && M::count() == M::MaxVolumes);
    assert(V::mount_count() == baseline_mounts + M::MaxVolumes);
    const auto reads3 = disk3.reads;
    assert(M::mount_fat32(device3, 1, "/disk3", third) == Result::CapacityExceeded);
    assert(!third && disk3.reads == reads3);
    assert(B::detach(device, ops, &disk));
    M::refresh();
    assert(M::inspect(first, managed_info) && managed_info.state == M::State::Failed);
    assert(M::inspect(second, managed_info) && managed_info.state == M::State::Mounted);
    assert(V::stat("/disk", info) == Result::DeviceFailed);
    assert(V::read_path("/disk2/DATA/PAYLOAD.BIN", 0, buffer, 1300, transferred) == Result::Ok);
    assert(transferred == 1300);
    for (uint32_t i = 0; i < transferred; ++i) assert(buffer[i] == pattern(i));
    assert(M::mount_fat32(device3, 1, "/disk3", third) == Result::CapacityExceeded);
    assert(!third && disk3.reads == reads3);
    assert(M::unmount(first) == Result::Ok);
    assert(M::mount_fat32(device3, 1, "/disk3", third) == Result::Ok);
    assert(third != first && third != second);
    assert(!M::inspect(first, managed_info));
    assert(M::enumerate(0, managed_info));
    const auto enumerated = managed_info.id;
    assert(M::enumerate(1, managed_info) && managed_info.id != enumerated);
    assert(!M::enumerate(2, managed_info));
    assert(M::unmount(second) == Result::Ok);
    assert(M::unmount(third) == Result::Ok);
    assert(B::reattach(device, geometry, ops, &disk));
    assert(M::count() == 0 && V::mount_count() == baseline_mounts);
    assert(disk.data == original && disk2.data == original && disk3.data == original);
    assert(!disk.writes && !disk.flushes && !disk2.writes && !disk2.flushes && !disk3.writes && !disk3.flushes);
    std::puts("[PASS] Storage Manager fixed capacity, failed slot retention, independent media isolation and slot reuse");
    return 0;
}
