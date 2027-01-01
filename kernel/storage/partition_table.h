#ifndef YUANXIANGOS_PARTITION_TABLE_H
#define YUANXIANGOS_PARTITION_TABLE_H

#include "block_device.h"

namespace YuanxiangOS::Storage::PartitionTable {

// Bounded first implementation for native 512-byte logical sectors.
// Discovery is strictly read-only and never repairs disk metadata.
constexpr uint32_t MaxPartitions = 128;
constexpr uint32_t MaxGptEntries = 128;
constexpr uint32_t GptEntryBytes = 128;

using Guid = uint8_t[16];

enum class Scheme : uint8_t {
    None = 0,
    Mbr,
    Gpt
};

enum class ScanResult : uint8_t {
    Ok = 0,
    NoTable,
    InvalidArgument,
    InvalidTable,
    Unsupported,
    CapacityExceeded,
    IoFailure
};

struct Partition {
    uint32_t index;
    uint64_t first_lba;
    uint64_t sector_count;
    uint8_t mbr_type;
    bool bootable;
    Guid type_guid;
    Guid unique_guid;
    uint64_t attributes;
};

struct Table {
    Scheme scheme;
    DeviceId device;
    MediaGeneration generation;
    uint64_t disk_sectors;
    uint32_t count;
    Partition entries[MaxPartitions];
};

// A failed scan must leave output empty. On I/O failure, io_result
// preserves the exact parent BlockDevice error instead of hiding it.
ScanResult scan(DeviceId device, Table& output, Result& io_result);

// Read a validated partition-relative range without access to adjacent
// partitions or partition metadata. No write or flush interface yet.
// Validate the attachment generation, geometry and online state.
// A stale snapshot must be discarded and scanned again after reattachment.
bool media_current(const Table& table);

// Revalidate the parent attachment before dispatch.
Result read(const Table& table, uint32_t index, uint64_t relative_lba,
            uint32_t sectors, void* destination, uint32_t buffer_bytes);

}
#endif
