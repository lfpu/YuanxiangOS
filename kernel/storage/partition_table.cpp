#include "partition_table.h"
#include "partition_encoding.h"

namespace YuanxiangOS::Storage::PartitionTable {
namespace {
namespace E = PartitionEncoding;

struct GptHeader {
    uint64_t current;
    uint64_t alternate;
    uint64_t first_usable;
    uint64_t last_usable;
    uint64_t entries_lba;
    uint32_t entry_count;
    uint32_t entries_crc;
    Guid disk_guid;
};

// Serialized kernel main context only.
static Table candidate{};
static bool scanning = false;

ScanResult fetch(DeviceId device, uint64_t lba, uint8_t* buffer, Result& io) {
    io = BlockDevice::read(device, lba, 1, buffer, SectorBytes);
    return io == Result::Ok ? ScanResult::Ok : ScanResult::IoFailure;
}

bool append(const Partition& part) {
    if (candidate.count >= MaxPartitions) return false;
    for (uint32_t i = 0; i < candidate.count; ++i) {
        const auto& previous = candidate.entries[i];
        if (E::overlap(previous.first_lba, previous.sector_count, part.first_lba, part.sector_count)) return false;
        if (candidate.scheme == Scheme::Gpt && E::equal(previous.unique_guid, part.unique_guid, 16)) return false;
    }
    candidate.entries[candidate.count++] = part;
    return true;
}

ScanResult parse_mbr(const uint8_t* sector, bool& protective) {
    protective = false;
    if (E::le16(sector + 510) != 0xaa55u) return ScanResult::NoTable;
    candidate.scheme = Scheme::Mbr;
    uint32_t occupied = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint8_t* entry = sector + 446 + i * 16;
        const uint8_t type = entry[4];
        if (!type) {
            if (!E::zero(entry, 16)) return ScanResult::InvalidTable;
            continue;
        }
        ++occupied;
        if (entry[0] != 0 && entry[0] != 0x80) return ScanResult::InvalidTable;
        const uint64_t first = E::le32(entry + 8);
        const uint64_t count = E::le32(entry + 12);
        if (!first || !E::valid_range(first, count, candidate.disk_sectors)) return ScanResult::InvalidTable;
        if (type == 0xee) {
            const uint64_t available = candidate.disk_sectors - 1;
            const uint64_t expected = available > UINT32_MAX ? UINT32_MAX : available;
            if (first != 1 || count != expected || entry[0] != 0) return ScanResult::InvalidTable;
            protective = true;
            continue;
        }
        if (type == 0x05 || type == 0x0f || type == 0x85) return ScanResult::Unsupported;
        Partition part{};
        part.index = i + 1;
        part.first_lba = first;
        part.sector_count = count;
        part.mbr_type = type;
        part.bootable = entry[0] == 0x80;
        if (!append(part)) return ScanResult::InvalidTable;
    }
    if (protective && occupied != 1) return ScanResult::Unsupported;
    return ScanResult::Ok;
}

ScanResult parse_header(uint64_t lba, GptHeader& output, Result& io) {
    uint8_t sector[SectorBytes]{};
    const auto result = fetch(candidate.device, lba, sector, io);
    if (result != ScanResult::Ok) return result;
    constexpr uint8_t signature[] = {'E','F','I',' ','P','A','R','T'};
    if (!E::equal(sector, signature, 8)) return ScanResult::InvalidTable;
    if (E::le32(sector + 8) != 0x00010000u) return ScanResult::Unsupported;
    const uint32_t header_bytes = E::le32(sector + 12);
    if (header_bytes < 92 || header_bytes > SectorBytes || E::le32(sector + 20))
        return ScanResult::InvalidTable;
    const uint32_t expected_crc = E::le32(sector + 16);
    for (unsigned i = 16; i < 20; ++i) sector[i] = 0;
    E::Crc32 crc;
    crc.update(sector, header_bytes);
    if (crc.value() != expected_crc) return ScanResult::InvalidTable;
    output.current = E::le64(sector + 24);
    output.alternate = E::le64(sector + 32);
    output.first_usable = E::le64(sector + 40);
    output.last_usable = E::le64(sector + 48);
    for (unsigned i = 0; i < 16; ++i) output.disk_guid[i] = sector[56 + i];
    output.entries_lba = E::le64(sector + 72);
    output.entry_count = E::le32(sector + 80);
    output.entries_crc = E::le32(sector + 88);
    if (E::le32(sector + 84) != GptEntryBytes) return ScanResult::Unsupported;
    if (!output.entry_count) return ScanResult::InvalidTable;
    if (output.entry_count > MaxGptEntries) return ScanResult::CapacityExceeded;
    const uint64_t last = candidate.disk_sectors - 1;
    const uint64_t array_sectors = (uint64_t(output.entry_count) * GptEntryBytes + SectorBytes - 1) / SectorBytes;
    if (output.current != lba || output.alternate != (lba == 1 ? last : 1) ||
        output.first_usable < 2 || output.last_usable < output.first_usable ||
        output.last_usable >= last || E::zero(output.disk_guid, 16) ||
        !E::valid_range(output.entries_lba, array_sectors, candidate.disk_sectors))
        return ScanResult::InvalidTable;
    if (lba == 1) {
        if (output.entries_lba < 2 || output.entries_lba >= output.first_usable ||
            array_sectors > output.first_usable - output.entries_lba) return ScanResult::InvalidTable;
    } else {
        if (output.entries_lba <= output.last_usable || output.entries_lba >= last ||
            array_sectors > last - output.entries_lba) return ScanResult::InvalidTable;
    }
    return ScanResult::Ok;
}

bool same_header(const GptHeader& a, const GptHeader& b) {
    return a.current == b.alternate && a.alternate == b.current &&
           a.first_usable == b.first_usable && a.last_usable == b.last_usable &&
           a.entry_count == b.entry_count && a.entries_crc == b.entries_crc &&
           E::equal(a.disk_guid, b.disk_guid, 16);
}

ScanResult parse_gpt(Result& io) {
    if (candidate.disk_sectors < 6) return ScanResult::InvalidTable;
    GptHeader primary{}, backup{};
    auto result = parse_header(1, primary, io);
    if (result != ScanResult::Ok) return result;
    result = parse_header(candidate.disk_sectors - 1, backup, io);
    if (result != ScanResult::Ok) return result;
    if (!same_header(primary, backup)) return ScanResult::InvalidTable;
    candidate.scheme = Scheme::Gpt;
    candidate.count = 0;
    uint8_t sector[SectorBytes]{}, alternate[SectorBytes]{};
    E::Crc32 primary_crc, backup_crc;
    uint32_t index = 0;
    while (index < primary.entry_count) {
        const uint64_t offset = uint64_t(index) * GptEntryBytes / SectorBytes;
        result = fetch(candidate.device, primary.entries_lba + offset, sector, io);
        if (result != ScanResult::Ok) return result;
        result = fetch(candidate.device, backup.entries_lba + offset, alternate, io);
        if (result != ScanResult::Ok) return result;
        uint32_t remaining = primary.entry_count - index;
        if (remaining > SectorBytes / GptEntryBytes) remaining = SectorBytes / GptEntryBytes;
        const uint32_t bytes = remaining * GptEntryBytes;
        primary_crc.update(sector, bytes);
        backup_crc.update(alternate, bytes);
        if (!E::equal(sector, alternate, bytes)) return ScanResult::InvalidTable;
        for (uint32_t slot = 0; slot < remaining; ++slot, ++index) {
            const uint8_t* entry = sector + slot * GptEntryBytes;
            if (E::zero(entry, 16)) continue;
            if (E::zero(entry + 16, 16)) return ScanResult::InvalidTable;
            const uint64_t first = E::le64(entry + 32);
            const uint64_t last = E::le64(entry + 40);
            if (first < primary.first_usable || last < first || last > primary.last_usable)
                return ScanResult::InvalidTable;
            Partition part{};
            part.index = index + 1;
            part.first_lba = first;
            part.sector_count = last - first + 1;
            part.attributes = E::le64(entry + 48);
            for (unsigned i = 0; i < 16; ++i) {
                part.type_guid[i] = entry[i];
                part.unique_guid[i] = entry[16 + i];
            }
            if (!append(part)) return ScanResult::InvalidTable;
        }
    }
    if (primary_crc.value() != primary.entries_crc || backup_crc.value() != backup.entries_crc)
        return ScanResult::InvalidTable;
    return ScanResult::Ok;
}

ScanResult scan_internal(DeviceId device, Result& io) {
    DeviceInfo info{};
    if (!BlockDevice::inspect(device, info)) {
        io = Result::NoDevice;
        return ScanResult::IoFailure;
    }
    if (!info.online) {
        io = Result::DeviceFailed;
        return ScanResult::IoFailure;
    }
    if (info.geometry.sector_bytes != SectorBytes || !info.geometry.sector_count)
        return ScanResult::Unsupported;
    if (info.generation == InvalidGeneration) {
        io = Result::DeviceFailed;
        return ScanResult::IoFailure;
    }
    candidate.device = device;
    candidate.generation = info.generation;
    candidate.disk_sectors = info.geometry.sector_count;
    uint8_t sector[SectorBytes]{};
    auto result = fetch(device, 0, sector, io);
    if (result != ScanResult::Ok) return result;
    bool protective = false;
    result = parse_mbr(sector, protective);
    if (result != ScanResult::Ok) return result;
    return protective ? parse_gpt(io) : ScanResult::Ok;
}
}

ScanResult scan(DeviceId device, Table& output, Result& io_result) {
    output = {};
    io_result = Result::Ok;
    if (!device) return ScanResult::InvalidArgument;
    if (scanning) {
        io_result = Result::Busy;
        return ScanResult::IoFailure;
    }
    scanning = true;
    candidate = {};
    auto result = scan_internal(device, io_result);
    if (result == ScanResult::Ok) {
        if (media_current(candidate)) output = candidate;
        else {
            io_result = Result::DeviceFailed;
            result = ScanResult::IoFailure;
        }
    }
    candidate = {};
    scanning = false;
    return result;
}

bool media_current(const Table& table) {
    DeviceInfo info{};
    return table.device != InvalidDevice && table.generation != InvalidGeneration &&
           BlockDevice::inspect(table.device, info) && info.online &&
           info.generation == table.generation &&
           info.geometry.sector_count == table.disk_sectors &&
           info.geometry.sector_bytes == SectorBytes;
}

Result read(const Table& table, uint32_t index, uint64_t relative_lba,
            uint32_t sectors, void* destination, uint32_t buffer_bytes) {
    if (!index || !sectors || !destination || !table.device ||
        table.count > MaxPartitions ||
        (table.scheme != Scheme::Mbr && table.scheme != Scheme::Gpt)) return Result::InvalidArgument;
    DeviceInfo info{};
    if (!BlockDevice::inspect(table.device, info)) return Result::NoDevice;
    if (!info.online || table.generation == InvalidGeneration ||
        info.generation != table.generation ||
        info.geometry.sector_count != table.disk_sectors ||
        info.geometry.sector_bytes != SectorBytes) return Result::DeviceFailed;
    for (uint32_t i = 0; i < table.count; ++i) {
        const auto& part = table.entries[i];
        if (part.index != index) continue;
        if (!part.first_lba || !E::valid_range(part.first_lba, part.sector_count, table.disk_sectors))
            return Result::InvalidArgument;
        if (!E::valid_range(relative_lba, sectors, part.sector_count)) return Result::OutOfRange;
        return BlockDevice::read(table.device, part.first_lba + relative_lba,
                                 sectors, destination, buffer_bytes);
    }
    return Result::InvalidArgument;
}

}
