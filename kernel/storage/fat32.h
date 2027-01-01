#ifndef YUANXIANGOS_STORAGE_FAT32_H
#define YUANXIANGOS_STORAGE_FAT32_H

#include "fat32_layout.h"
#include "partition_table.h"
#include "../vfs/vfs.h"

namespace YuanxiangOS::Storage::Fat32 {

// Bounded read-only backend for trusted, serialized kernel main context.
// The caller must prevent media replacement while mounted.
constexpr uint32_t MaxNodes = 128;
constexpr uint32_t MaxChainClusters = 4096;
constexpr uint32_t MaxDirectorySectors = 256;
constexpr uint32_t MaxPathDepth = 8;
constexpr uint32_t MaxOperationReads = 16384;

struct Node {
    Vfs::NodeInfo info;
    uint32_t first_cluster;
    uint64_t entry_sector;
    uint32_t entry_offset;
};

struct Volume {
    const PartitionTable::Table* table;
    uint32_t partition_index;
    Layout layout;
    Vfs::MountId mount_id;
    bool ready;
    bool failed;
    uint32_t node_count;
    Node nodes[MaxNodes];
    uint32_t visited[MaxChainClusters];
    uint32_t visited_count;
    uint32_t remaining_reads;
    uint8_t sector[SectorSize];
    uint8_t fat_sector[SectorSize];
};

// Table and Volume storage must remain valid until successful unmount.
// Only read-only parent devices are accepted by this first implementation.
Vfs::Result initialize(Volume& volume, const PartitionTable::Table& table,
                       uint32_t partition_index);
Vfs::Result mount(Volume& volume, const char* path);
Vfs::Result unmount(Volume& volume);
const Vfs::Operations& operations();

}
#endif
