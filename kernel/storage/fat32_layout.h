#ifndef YUANXIANGOS_FAT32_LAYOUT_H
#define YUANXIANGOS_FAT32_LAYOUT_H

#include <stdint.h>
#include "partition_encoding.h"

namespace YuanxiangOS::Storage::Fat32 {

constexpr uint32_t SectorSize = 512;
constexpr uint32_t MinimumClusters = 65525;
constexpr uint32_t MaximumClusters = 0x0fffffeeu;
constexpr uint32_t EndOfChain = 0x0ffffff8u;
constexpr uint32_t BadCluster = 0x0ffffff7u;
constexpr uint32_t ReservedCluster = 0x0ffffff0u;
constexpr uint32_t ClusterMask = 0x0fffffffu;

enum class LayoutResult : uint8_t {
    Ok, Invalid, Unsupported
};

struct Layout {
    uint32_t total_sectors;
    uint32_t sectors_per_cluster;
    uint32_t reserved_sectors;
    uint32_t fat_count;
    uint32_t fat_sectors;
    uint32_t active_fat;
    uint32_t data_start;
    uint32_t cluster_count;
    uint32_t root_cluster;
    bool mirrored;
};

namespace Encoding = YuanxiangOS::Storage::PartitionEncoding;

inline bool valid_cluster(const Layout& layout, uint32_t cluster) {
    return cluster >= 2 && cluster < ReservedCluster &&
           uint64_t(cluster) < uint64_t(layout.cluster_count) + 2u;
}

inline LayoutResult parse_layout(const uint8_t* boot, uint32_t bytes,
                                 uint64_t partition_sectors, Layout& output) {
    output = {};
    if (!boot || bytes != SectorSize || !partition_sectors) return LayoutResult::Invalid;
    if (boot[510] != 0x55 || boot[511] != 0xaa) return LayoutResult::Invalid;
    if (Encoding::le16(boot + 11) != SectorSize) return LayoutResult::Unsupported;
    const uint32_t spc = boot[13];
    if (!spc || spc > 64 || (spc & (spc - 1u))) return LayoutResult::Unsupported;
    const uint32_t reserved = Encoding::le16(boot + 14);
    const uint32_t fats = boot[16];
    const uint32_t total = Encoding::le32(boot + 32);
    const uint32_t fat_size = Encoding::le32(boot + 36);
    const uint32_t flags = Encoding::le16(boot + 40);
    const uint32_t root = Encoding::le32(boot + 44);
    if (!reserved || !fats || fats > 2 || !total || !fat_size || total > partition_sectors)
        return LayoutResult::Invalid;
    if (Encoding::le16(boot + 17) || Encoding::le16(boot + 19) || Encoding::le16(boot + 22) ||
        Encoding::le16(boot + 42)) return LayoutResult::Unsupported;
    if (flags & ~0x008fu) return LayoutResult::Unsupported;
    const bool mirrored = !(flags & 0x80u);
    const uint32_t active = mirrored ? 0 : flags & 0x0fu;
    if (active >= fats) return LayoutResult::Invalid;
    const uint64_t data_start = uint64_t(reserved) + uint64_t(fats) * fat_size;
    if (data_start >= total) return LayoutResult::Invalid;
    const uint64_t clusters = (total - data_start) / spc;
    if (clusters < MinimumClusters || clusters > MaximumClusters) return LayoutResult::Unsupported;
    if (uint64_t(fat_size) * SectorSize / 4u < clusters + 2u) return LayoutResult::Invalid;
    const Layout candidate{total, spc, reserved, fats, fat_size, active,
                           static_cast<uint32_t>(data_start), static_cast<uint32_t>(clusters), root, mirrored};
    if (!valid_cluster(candidate, root)) return LayoutResult::Invalid;
    output = candidate;
    return LayoutResult::Ok;
}

inline bool cluster_sector(const Layout& layout, uint32_t cluster, uint64_t& sector) {
    sector = 0;
    if (!valid_cluster(layout, cluster)) return false;
    const uint64_t start = uint64_t(layout.data_start) + uint64_t(cluster - 2u) * layout.sectors_per_cluster;
    if (start >= layout.total_sectors || layout.sectors_per_cluster > layout.total_sectors - start) return false;
    sector = start;
    return true;
}

}
#endif
