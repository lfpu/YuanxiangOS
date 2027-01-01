#include "../../kernel/storage/partition_table.h"
#include "../../kernel/storage/partition_encoding.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::Storage;
namespace P = PartitionTable;
namespace E = PartitionEncoding;
namespace B = BlockDevice;

constexpr uint32_t DiskSectors = 256;
struct FakeDisk {
    uint8_t data[DiskSectors][SectorBytes]{};
    bool online = true;
    uint64_t fail_lba = UINT64_MAX;
    Result failure = Result::IoError;
    uint32_t reads = 0;
    uint32_t writes = 0;
    uint32_t flushes = 0;
};

static FakeDisk disk;
static P::Table table;
static DeviceId device;
static Result io;

static bool ready(void* context) {
    return static_cast<FakeDisk*>(context)->online;
}

static Result read_disk(void* context, uint64_t lba, uint32_t count, void* output) {
    auto& d = *static_cast<FakeDisk*>(context);
    ++d.reads;
    assert(E::valid_range(lba, count, DiskSectors));
    if (d.fail_lba >= lba && d.fail_lba - lba < count) return d.failure;
    std::memcpy(output, d.data[lba], count * SectorBytes);
    return Result::Ok;
}

static Result write_disk(void* context, uint64_t, uint32_t, const void*) {
    ++static_cast<FakeDisk*>(context)->writes;
    return Result::IoError;
}

static Result flush_disk(void* context) {
    ++static_cast<FakeDisk*>(context)->flushes;
    return Result::IoError;
}

static void put32(uint8_t* output, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) output[i] = uint8_t(value >> (i * 8));
}

static void put64(uint8_t* output, uint64_t value) {
    put32(output, uint32_t(value));
    put32(output + 4, uint32_t(value >> 32));
}

static uint32_t crc(const uint8_t* data, uint32_t bytes) {
    E::Crc32 result;
    result.update(data, bytes);
    return result.value();
}

static void clear_disk() {
    std::memset(disk.data, 0, sizeof(disk.data));
    disk.online = true;
    disk.fail_lba = UINT64_MAX;
}

static void mbr_entry(unsigned index, uint8_t type, uint32_t first, uint32_t count, uint8_t boot = 0) {
    auto* entry = disk.data[0] + 446 + index * 16;
    std::memset(entry, 0, 16);
    entry[0] = boot;
    entry[4] = type;
    put32(entry + 8, first);
    put32(entry + 12, count);
    disk.data[0][510] = 0x55;
    disk.data[0][511] = 0xaa;
}

static void expect_failure(P::ScanResult expected, Result expected_io = Result::Ok) {
    table.count = 99;
    assert(P::scan(device, table, io) == expected);
    assert(io == expected_io);
    assert(table.scheme == P::Scheme::None && table.count == 0);
    assert(table.device == InvalidDevice && table.disk_sectors == 0);
}

static void test_mbr() {
    clear_disk();
    expect_failure(P::ScanResult::NoTable);
    mbr_entry(0, 0x83, 32, 64, 0x80);
    mbr_entry(2, 0x0c, 128, 128);
    assert(P::scan(device, table, io) == P::ScanResult::Ok);
    assert(io == Result::Ok && table.scheme == P::Scheme::Mbr);
    assert(table.device == device && table.disk_sectors == DiskSectors);
    assert(table.count == 2);
    assert(table.entries[0].index == 1 && table.entries[0].bootable);
    assert(table.entries[0].first_lba == 32 && table.entries[0].sector_count == 64);
    assert(table.entries[0].mbr_type == 0x83);
    assert(table.entries[1].index == 3 && !table.entries[1].bootable);
    assert(table.entries[1].first_lba == 128 && table.entries[1].sector_count == 128);
    uint8_t buffer[SectorBytes * 2]{};
    std::memset(disk.data[32], 0xa5, SectorBytes);
    std::memset(disk.data[95], 0x5a, SectorBytes);
    std::memset(disk.data[255], 0x77, SectorBytes);
    assert(P::read(table, 1, 0, 1, buffer, sizeof(buffer)) == Result::Ok);
    assert(buffer[0] == 0xa5 && buffer[511] == 0xa5);
    assert(P::read(table, 1, 63, 1, buffer, sizeof(buffer)) == Result::Ok);
    assert(buffer[0] == 0x5a);
    assert(P::read(table, 3, 127, 1, buffer, sizeof(buffer)) == Result::Ok);
    assert(buffer[0] == 0x77);
    const uint32_t previous_reads = disk.reads;
    assert(P::read(table, 1, 64, 1, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(P::read(table, 1, 63, 2, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(P::read(table, 1, UINT64_MAX, 2, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(P::read(table, 1, 0, 0, buffer, sizeof(buffer)) == Result::InvalidArgument);
    assert(P::read(table, 1, 0, 1, nullptr, sizeof(buffer)) == Result::InvalidArgument);
    assert(P::read(table, 1, 0, 1, buffer, 511) == Result::InvalidArgument);
    assert(P::read(table, 2, 0, 1, buffer, sizeof(buffer)) == Result::InvalidArgument);
    assert(disk.reads == previous_reads);
    disk.online = false;
    assert(P::read(table, 1, 0, 1, buffer, sizeof(buffer)) == Result::DeviceFailed);
    assert(disk.reads == previous_reads);
    expect_failure(P::ScanResult::IoFailure, Result::DeviceFailed);
    disk.online = true;
    disk.fail_lba = 0;
    disk.failure = Result::Timeout;
    expect_failure(P::ScanResult::IoFailure, Result::Timeout);
    disk.fail_lba = UINT64_MAX;

    clear_disk();
    mbr_entry(0, 0x83, 32, 64);
    mbr_entry(1, 0x83, 95, 32);
    expect_failure(P::ScanResult::InvalidTable);
    clear_disk();
    mbr_entry(0, 0x83, 250, 7);
    expect_failure(P::ScanResult::InvalidTable);
    mbr_entry(0, 0x83, 0, 32);
    expect_failure(P::ScanResult::InvalidTable);
    mbr_entry(0, 0x83, 32, 0);
    expect_failure(P::ScanResult::InvalidTable);
    mbr_entry(0, 0x83, 32, 32, 0x7f);
    expect_failure(P::ScanResult::InvalidTable);
    mbr_entry(0, 0x0f, 32, 32);
    expect_failure(P::ScanResult::Unsupported);
    clear_disk();
    mbr_entry(0, 0xee, 1, DiskSectors - 1);
    mbr_entry(1, 0x83, 64, 32);
    expect_failure(P::ScanResult::Unsupported);
    clear_disk();
    mbr_entry(0, 0xee, 1, DiskSectors - 2);
    expect_failure(P::ScanResult::InvalidTable);
    std::puts("PASS: MBR primary partitions, sparse indices, bounded reads, overlap, protective MBR and exact I/O errors");
}

constexpr uint32_t PrimaryArray = 2;
constexpr uint32_t BackupArray = DiskSectors - 33;
constexpr uint32_t EntryCount = 128;
constexpr uint32_t ArrayBytes = EntryCount * P::GptEntryBytes;

static void update_header_crc(uint32_t lba) {
    auto* header = disk.data[lba];
    put32(header + 16, 0);
    put32(header + 16, crc(header, E::le32(header + 12)));
}

static void gpt_header(uint32_t lba, uint32_t alternate, uint32_t array_lba, uint32_t array_crc) {
    auto* header = disk.data[lba];
    std::memset(header, 0, SectorBytes);
    std::memcpy(header, "EFI PART", 8);
    put32(header + 8, 0x00010000u);
    put32(header + 12, 92);
    put64(header + 24, lba);
    put64(header + 32, alternate);
    put64(header + 40, 34);
    put64(header + 48, BackupArray - 1);
    header[56] = 0x42;
    put64(header + 72, array_lba);
    put32(header + 80, EntryCount);
    put32(header + 84, P::GptEntryBytes);
    put32(header + 88, array_crc);
    update_header_crc(lba);
}

static uint8_t* gpt_entry(uint32_t index) {
    return disk.data[PrimaryArray + index / 4] + (index % 4) * P::GptEntryBytes;
}

static void set_gpt_entry(uint32_t index, uint64_t first, uint64_t last, uint8_t identity) {
    auto* entry = gpt_entry(index);
    std::memset(entry, 0, P::GptEntryBytes);
    entry[0] = 0xaf;
    entry[16] = identity;
    put64(entry + 32, first);
    put64(entry + 40, last);
    put64(entry + 48, 4);
}

static void sync_gpt() {
    std::memcpy(disk.data[BackupArray], disk.data[PrimaryArray], ArrayBytes);
    const uint32_t array_crc = crc(disk.data[PrimaryArray], ArrayBytes);
    gpt_header(1, DiskSectors - 1, PrimaryArray, array_crc);
    gpt_header(DiskSectors - 1, 1, BackupArray, array_crc);
}

static void create_gpt() {
    clear_disk();
    mbr_entry(0, 0xee, 1, DiskSectors - 1);
    set_gpt_entry(0, 40, 79, 1);
    set_gpt_entry(127, 128, BackupArray - 1, 2);
    sync_gpt();
}

static void test_gpt() {
    create_gpt();
    assert(P::scan(device, table, io) == P::ScanResult::Ok);
    assert(io == Result::Ok && table.scheme == P::Scheme::Gpt);
    assert(table.count == 2 && table.device == device);
    assert(table.entries[0].index == 1);
    assert(table.entries[0].first_lba == 40 && table.entries[0].sector_count == 40);
    assert(table.entries[0].type_guid[0] == 0xaf);
    assert(table.entries[0].unique_guid[0] == 1 && table.entries[0].attributes == 4);
    assert(table.entries[1].index == 128);
    assert(table.entries[1].first_lba == 128);
    assert(table.entries[1].sector_count == BackupArray - 128);
    uint8_t buffer[SectorBytes * 2]{};
    std::memset(disk.data[40], 0xa1, SectorBytes);
    std::memset(disk.data[79], 0xb2, SectorBytes);
    assert(P::read(table, 1, 0, 1, buffer, sizeof(buffer)) == Result::Ok);
    assert(buffer[0] == 0xa1);
    assert(P::read(table, 1, 39, 1, buffer, sizeof(buffer)) == Result::Ok);
    assert(buffer[0] == 0xb2);
    const uint32_t previous_reads = disk.reads;
    assert(P::read(table, 1, 39, 2, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(P::read(table, 128, BackupArray - 128, 1, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(disk.reads == previous_reads);

    create_gpt();
    disk.data[1][16] ^= 1;
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    disk.data[DiskSectors - 1][16] ^= 1;
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    disk.data[PrimaryArray][64] ^= 1;
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    disk.data[BackupArray][64] ^= 1;
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    disk.data[PrimaryArray][64] ^= 1;
    disk.data[BackupArray][64] ^= 1;
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    disk.data[DiskSectors - 1][56] ^= 1;
    update_header_crc(DiskSectors - 1);
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    put64(disk.data[1] + 32, DiskSectors - 2);
    update_header_crc(1);
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    put64(disk.data[1] + 72, 34);
    update_header_crc(1);
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    put64(disk.data[DiskSectors - 1] + 72, DiskSectors - 2);
    update_header_crc(DiskSectors - 1);
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    put32(disk.data[1] + 80, P::MaxGptEntries + 1);
    update_header_crc(1);
    expect_failure(P::ScanResult::CapacityExceeded);
    create_gpt();
    put32(disk.data[1] + 84, 256);
    update_header_crc(1);
    expect_failure(P::ScanResult::Unsupported);
    create_gpt();
    set_gpt_entry(127, 79, 100, 2);
    sync_gpt();
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    set_gpt_entry(127, 128, BackupArray - 1, 1);
    sync_gpt();
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    set_gpt_entry(127, 128, BackupArray - 1, 0);
    sync_gpt();
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    set_gpt_entry(0, 33, 79, 1);
    sync_gpt();
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    set_gpt_entry(127, 128, BackupArray, 2);
    sync_gpt();
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    set_gpt_entry(0, 80, 79, 1);
    sync_gpt();
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    set_gpt_entry(0, 40, UINT64_MAX, 1);
    sync_gpt();
    expect_failure(P::ScanResult::InvalidTable);
    create_gpt();
    disk.fail_lba = PrimaryArray + 31;
    disk.failure = Result::Timeout;
    expect_failure(P::ScanResult::IoFailure, Result::Timeout);
    create_gpt();
    disk.fail_lba = BackupArray + 31;
    disk.failure = Result::IoError;
    expect_failure(P::ScanResult::IoFailure, Result::IoError);
    create_gpt();
    disk.fail_lba = DiskSectors - 1;
    disk.failure = Result::DeviceFailed;
    expect_failure(P::ScanResult::IoFailure, Result::DeviceFailed);
    create_gpt();
    assert(P::scan(device, table, io) == P::ScanResult::Ok);
    assert(table.count == 2);
    disk.fail_lba = 40;
    disk.failure = Result::Timeout;
    assert(P::read(table, 1, 0, 1, buffer, sizeof(buffer)) == Result::Timeout);
    std::puts("PASS: GPT primary and backup headers, full entry-array CRC, sparse entries, metadata bounds, duplicate GUIDs, overlap and I/O failure recovery");
}

int main() {
    const uint8_t vector[] = {'1','2','3','4','5','6','7','8','9'};
    assert(crc(vector, sizeof(vector)) == 0xcbf43926u);
    E::Crc32 incremental;
    incremental.update(vector, 4);
    incremental.update(vector + 4, 5);
    assert(incremental.value() == 0xcbf43926u);
    const Operations operations{ready, read_disk, write_disk, flush_disk};
    device = B::register_device("partition-test", {DiskSectors, SectorBytes, 8, false, true}, operations, &disk);
    assert(device != InvalidDevice);
    assert(P::scan(InvalidDevice, table, io) == P::ScanResult::InvalidArgument);
    assert(table.count == 0 && table.device == InvalidDevice);
    assert(P::scan(UINT32_MAX, table, io) == P::ScanResult::IoFailure);
    assert(io == Result::NoDevice && table.count == 0);
    test_mbr();
    test_gpt();
    assert(disk.writes == 0 && disk.flushes == 0);
    std::puts("PASS: partition discovery remains strictly read-only on writable parent media");
    return 0;
}
