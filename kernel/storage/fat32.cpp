#include "fat32.h"
#include "../vfs/path.h"

namespace YuanxiangOS::Storage::Fat32 {
namespace {
using VResult = Vfs::Result;
namespace P = PartitionTable;

VResult check_media(Volume& volume) {
    if (!volume.ready || volume.failed || !volume.table)
        return VResult::DeviceFailed;
    if (!P::media_current(*volume.table)) {
        volume.failed = true;
        return VResult::DeviceFailed;
    }
    return VResult::Ok;
}

VResult read_sector(Volume& volume, uint64_t sector, uint8_t* destination) {
    if (!volume.ready || volume.failed || !volume.table) return VResult::DeviceFailed;
    if (sector >= volume.layout.total_sectors) return VResult::IoError;
    if (!volume.remaining_reads) return VResult::CapacityExceeded;
    --volume.remaining_reads;
    const auto result = P::read(*volume.table, volume.partition_index, sector, 1,
                                destination, SectorSize);
    if (result == Result::Ok) return VResult::Ok;
    if (result == Result::Busy) return VResult::Busy;
    // Do not resume a failed mounted volume against potentially changed media.
    volume.failed = true;
    if (result == Result::DeviceFailed || result == Result::NoDevice)
        return VResult::DeviceFailed;
    return VResult::IoError;
}

void begin_operation(Volume& volume) {
    volume.visited_count = 0;
    volume.remaining_reads = MaxOperationReads;
}

VResult visit(Volume& volume, uint32_t cluster) {
    if (!valid_cluster(volume.layout, cluster)) return VResult::IoError;
    if (volume.visited_count >= MaxChainClusters) return VResult::CapacityExceeded;
    for (uint32_t i = 0; i < volume.visited_count; ++i)
        if (volume.visited[i] == cluster) return VResult::IoError;
    volume.visited[volume.visited_count++] = cluster;
    return VResult::Ok;
}

VResult next_cluster(Volume& volume, uint32_t current, uint32_t& next, bool& end) {
    next = 0;
    end = false;
    if (!valid_cluster(volume.layout, current)) return VResult::IoError;
    const uint64_t offset = uint64_t(current) * 4u;
    const uint64_t sector = offset / SectorSize;
    const uint32_t position = static_cast<uint32_t>(offset % SectorSize);
    if (sector >= volume.layout.fat_sectors) return VResult::IoError;
    const uint64_t first = uint64_t(volume.layout.reserved_sectors) +
        uint64_t(volume.layout.active_fat) * volume.layout.fat_sectors + sector;
    auto status = read_sector(volume, first, volume.fat_sector);
    if (status != VResult::Ok) return status;
    const uint32_t value = Encoding::le32(volume.fat_sector + position) & ClusterMask;
    if (volume.layout.mirrored && volume.layout.fat_count == 2) {
        status = read_sector(volume, first + volume.layout.fat_sectors, volume.fat_sector);
        if (status != VResult::Ok) return status;
        if ((Encoding::le32(volume.fat_sector + position) & ClusterMask) != value)
            return VResult::IoError;
    }
    if (value >= EndOfChain) {
        end = true;
        return VResult::Ok;
    }
    if (!valid_cluster(volume.layout, value)) return VResult::IoError;
    next = value;
    return VResult::Ok;
}

// First implementation exposes ASCII short names only. Long filename
// slots, volume labels, deleted entries and dot entries are not exposed.
bool valid_name_char(uint8_t c) {
    if (c < 0x21 || c > 0x7e) return false;
    constexpr char forbidden[] = "\"*+,./:;<=>?[\\]|";
    for (uint32_t i = 0; forbidden[i]; ++i)
        if (c == static_cast<uint8_t>(forbidden[i])) return false;
    return true;
}

bool decode_short_name(const uint8_t* entry, char (&name)[Vfs::NameCapacity]) {
    uint32_t base = 8, extension = 3;
    while (base && entry[base - 1] == ' ') --base;
    while (extension && entry[8 + extension - 1] == ' ') --extension;
    if (!base) return false;
    uint32_t written = 0;
    for (uint32_t i = 0; i < base; ++i) {
        if (!valid_name_char(entry[i])) return false;
        char c = static_cast<char>(entry[i]);
        if ((entry[12] & 8u) && c >= 'A' && c <= 'Z') c += 'a' - 'A';
        name[written++] = c;
    }
    if (extension) {
        name[written++] = '.';
        for (uint32_t i = 0; i < extension; ++i) {
            if (!valid_name_char(entry[8 + i])) return false;
            char c = static_cast<char>(entry[8 + i]);
            if ((entry[12] & 16u) && c >= 'A' && c <= 'Z') c += 'a' - 'A';
            name[written++] = c;
        }
    }
    name[written] = 0;
    return true;
}

VResult decode_node(Volume& volume, const uint8_t* entry, uint64_t sector,
                    uint32_t offset, Node& node, bool& present) {
    node = {};
    present = false;
    const uint8_t attributes = entry[11];
    if (entry[0] == 0 || entry[0] == 0xe5 || entry[0] == '.' ||
        attributes == 0x0f || (attributes & 8u)) return VResult::Ok;
    if (attributes & 0xc0u) return VResult::IoError;
    if (!decode_short_name(entry, node.info.name)) return VResult::Unsupported;
    node.info.directory = (attributes & 0x10u) != 0;
    node.info.size = Encoding::le32(entry + 28);
    const uint32_t high = Encoding::le16(entry + 20);
    if (high & 0xf000u) return VResult::IoError;
    node.first_cluster = (high << 16) | Encoding::le16(entry + 26);
    if (node.info.directory) {
        if (node.info.size || !valid_cluster(volume.layout, node.first_cluster))
            return VResult::IoError;
    } else if (node.info.size) {
        if (!valid_cluster(volume.layout, node.first_cluster)) return VResult::IoError;
        const uint64_t cluster_bytes = uint64_t(volume.layout.sectors_per_cluster) * SectorSize;
        if (node.info.size > uint64_t(volume.layout.cluster_count) * cluster_bytes)
            return VResult::IoError;
    } else if (node.first_cluster && !valid_cluster(volume.layout, node.first_cluster)) {
        return VResult::IoError;
    }
    node.entry_sector = sector;
    node.entry_offset = offset;
    present = true;
    return VResult::Ok;
}

// Stable node identity is based on the directory entry location, not the
// first cluster: multiple empty files may legitimately have cluster zero.
VResult intern_node(Volume& volume, const Node& candidate, Vfs::NodeId& id) {
    id = 0;
    for (uint32_t i = 1; i < volume.node_count; ++i) {
        const auto& existing = volume.nodes[i];
        if (existing.entry_sector != candidate.entry_sector ||
            existing.entry_offset != candidate.entry_offset) continue;
        if (existing.first_cluster != candidate.first_cluster ||
            existing.info.size != candidate.info.size ||
            existing.info.directory != candidate.info.directory ||
            !Vfs::Path::equal(existing.info.name, candidate.info.name)) {
            volume.failed = true;
            return VResult::DeviceFailed;
        }
        id = i + 1u;
        return VResult::Ok;
    }
    if (volume.node_count >= MaxNodes) return VResult::CapacityExceeded;
    volume.nodes[volume.node_count] = candidate;
    id = ++volume.node_count;
    return VResult::Ok;
}

const Node* resolve_node(const Volume& volume, Vfs::NodeId id) {
    if (!id || id > volume.node_count) return nullptr;
    return &volume.nodes[id - 1u];
}

// Scan a directory by visible entry index or case-insensitive short name.
// Both scans share the same bounds and corruption detection rules.
VResult scan_directory(Volume& volume, uint32_t first_cluster,
                       const char* name, uint32_t wanted_index,
                       Node& output, bool& present) {
    output = {};
    present = false;
    volume.visited_count = 0;
    uint32_t cluster = first_cluster;
    uint32_t sectors_scanned = 0;
    uint32_t index = 0;
    for (;;) {
        auto status = visit(volume, cluster);
        if (status != VResult::Ok) return status;
        uint64_t start = 0;
        if (!cluster_sector(volume.layout, cluster, start)) return VResult::IoError;
        for (uint32_t s = 0; s < volume.layout.sectors_per_cluster; ++s) {
            if (sectors_scanned >= MaxDirectorySectors) return VResult::CapacityExceeded;
            ++sectors_scanned;
            status = read_sector(volume, start + s, volume.sector);
            if (status != VResult::Ok) return status;
            for (uint32_t offset = 0; offset < SectorSize; offset += 32) {
                const uint8_t* entry = volume.sector + offset;
                if (!entry[0]) return VResult::Ok;
                Node candidate{};
                bool visible = false;
                status = decode_node(volume, entry, start + s, offset, candidate, visible);
                if (status != VResult::Ok) return status;
                if (!visible) continue;
                if (name ? Vfs::Path::equal(name, candidate.info.name) : index == wanted_index) {
                    output = candidate;
                    present = true;
                    return VResult::Ok;
                }
                ++index;
            }
        }
        uint32_t next = 0;
        bool end = false;
        status = next_cluster(volume, cluster, next, end);
        if (status != VResult::Ok) return status;
        if (end) return VResult::Ok;
        cluster = next;
    }
}

VResult backend_lookup(void* context, const char* path, Vfs::NodeId& id,
                       Vfs::NodeInfo& info) {
    id = 0;
    info = {};
    if (!context) return VResult::InvalidArgument;
    auto& volume = *static_cast<Volume*>(context);
    if (check_media(volume) != VResult::Ok) return VResult::DeviceFailed;
    char normalized[Vfs::PathCapacity]{};
    if (!Vfs::Path::normalize(path, normalized)) return VResult::InvalidArgument;
    begin_operation(volume);
    Node current = volume.nodes[0];
    Vfs::NodeId current_id = 1;
    const char* cursor = normalized + 1;
    uint32_t depth = 0;
    while (*cursor) {
        if (++depth > MaxPathDepth) return VResult::CapacityExceeded;
        if (!current.info.directory) return VResult::NotDirectory;
        char component[Vfs::NameCapacity]{};
        uint32_t length = 0;
        while (*cursor && *cursor != '/') {
            if (length + 1 >= sizeof(component)) return VResult::InvalidArgument;
            component[length++] = *cursor++;
        }
        if (*cursor == '/') ++cursor;
        Node candidate{};
        bool present = false;
        auto status = scan_directory(volume, current.first_cluster, component, 0, candidate, present);
        if (status != VResult::Ok) return status;
        if (!present) return VResult::NotFound;
        status = intern_node(volume, candidate, current_id);
        if (status != VResult::Ok) return status;
        current = candidate;
    }
    id = current_id;
    info = current.info;
    return VResult::Ok;
}

VResult backend_list(void* context, Vfs::NodeId id, uint32_t index,
                     Vfs::NodeInfo& info, bool& present) {
    info = {};
    present = false;
    if (!context) return VResult::InvalidArgument;
    auto& volume = *static_cast<Volume*>(context);
    if (check_media(volume) != VResult::Ok) return VResult::DeviceFailed;
    const auto* directory = resolve_node(volume, id);
    if (!directory) return VResult::InvalidHandle;
    if (!directory->info.directory) return VResult::NotDirectory;
    begin_operation(volume);
    Node candidate{};
    bool found = false;
    const auto status = scan_directory(volume, directory->first_cluster, nullptr, index, candidate, found);
    if (status != VResult::Ok) return status;
    if (found) {
        info = candidate.info;
        present = true;
    }
    return VResult::Ok;
}

VResult backend_read(void* context, Vfs::NodeId id, uint64_t offset,
                     void* destination, uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    if (!context || (!destination && bytes) || bytes > Vfs::MaxReadBytes)
        return VResult::InvalidArgument;
    auto& volume = *static_cast<Volume*>(context);
    if (check_media(volume) != VResult::Ok) return VResult::DeviceFailed;
    const auto* node = resolve_node(volume, id);
    if (!node) return VResult::InvalidHandle;
    if (node->info.directory) return VResult::IsDirectory;
    if (!bytes || offset >= node->info.size) return VResult::Ok;
    const uint64_t available = node->info.size - offset;
    if (bytes > available) bytes = static_cast<uint32_t>(available);
    const uint64_t cluster_bytes = uint64_t(volume.layout.sectors_per_cluster) * SectorSize;
    const uint64_t required_clusters = (node->info.size + cluster_bytes - 1u) / cluster_bytes;
    if (!required_clusters || required_clusters > MaxChainClusters) return VResult::CapacityExceeded;
    begin_operation(volume);
    uint32_t cluster = node->first_cluster;
    // Validate the entire bounded file chain before publishing any data.
    // Reject premature termination, excess allocation and cyclic chains.
    for (uint64_t i = 0; i < required_clusters; ++i) {
        auto status = visit(volume, cluster);
        if (status != VResult::Ok) return status;
        uint32_t next = 0;
        bool end = false;
        status = next_cluster(volume, cluster, next, end);
        if (status != VResult::Ok) return status;
        if (end != (i + 1u == required_clusters)) return VResult::IoError;
        cluster = next;
    }
    // Stage the complete request so an I/O error cannot expose partial data.
    uint8_t staging[Vfs::MaxReadBytes];
    uint32_t copied = 0;
    while (copied < bytes) {
        const uint64_t position = offset + copied;
        const uint32_t chain_index = static_cast<uint32_t>(position / cluster_bytes);
        const uint32_t within = static_cast<uint32_t>(position % cluster_bytes);
        if (chain_index >= volume.visited_count) return VResult::IoError;
        uint64_t start = 0;
        if (!cluster_sector(volume.layout, volume.visited[chain_index], start))
            return VResult::IoError;
        const auto status = read_sector(volume, start + within / SectorSize, volume.sector);
        if (status != VResult::Ok) return status;
        const uint32_t sector_offset = within % SectorSize;
        uint32_t count = SectorSize - sector_offset;
        if (count > bytes - copied) count = bytes - copied;
        for (uint32_t i = 0; i < count; ++i)
            staging[copied + i] = volume.sector[sector_offset + i];
        copied += count;
    }
    auto* output = static_cast<uint8_t*>(destination);
    for (uint32_t i = 0; i < copied; ++i) output[i] = staging[i];
    transferred = copied;
    return VResult::Ok;
}

VResult backend_health(void* context) {
    if (!context) return VResult::InvalidArgument;
    return check_media(*static_cast<Volume*>(context));
}

// Read-only filesystem on a read-only attachment with generation checks.
constexpr Vfs::Operations backend_operations{backend_lookup, backend_list, backend_read, backend_health, true};

}

const Vfs::Operations& operations() { return backend_operations; }

Vfs::Result initialize(Volume& volume, const PartitionTable::Table& table,
                       uint32_t partition_index) {
    if (volume.mount_id != Vfs::InvalidMount) return VResult::Busy;
    volume.ready = false;
    volume.failed = false;
    volume.table = nullptr;
    volume.node_count = 0;
    volume.layout = {};
    if (!partition_index || !table.device || table.count > P::MaxPartitions ||
        (table.scheme != P::Scheme::Mbr && table.scheme != P::Scheme::Gpt))
        return VResult::InvalidArgument;
    DeviceInfo device{};
    if (!BlockDevice::inspect(table.device, device) || !device.online ||
        table.generation == InvalidGeneration || device.generation != table.generation ||
        device.geometry.sector_count != table.disk_sectors) return VResult::DeviceFailed;
    if (!device.geometry.read_only) return VResult::Unsupported;
    const P::Partition* partition = nullptr;
    for (uint32_t i = 0; i < table.count; ++i) {
        if (table.entries[i].index == partition_index) {
            if (partition) return VResult::InvalidArgument;
            partition = &table.entries[i];
        }
    }
    if (!partition || !partition->first_lba ||
        !Encoding::valid_range(partition->first_lba, partition->sector_count, table.disk_sectors))
        return VResult::InvalidArgument;
    const auto io = P::read(table, partition_index, 0, 1, volume.sector, SectorSize);
    if (io != Result::Ok) {
        if (io == Result::Busy) return VResult::Busy;
        if (io == Result::NoDevice || io == Result::DeviceFailed) return VResult::DeviceFailed;
        return VResult::IoError;
    }
    const auto parsed = parse_layout(volume.sector, SectorSize, partition->sector_count, volume.layout);
    if (parsed == LayoutResult::Unsupported) return VResult::Unsupported;
    if (parsed != LayoutResult::Ok) return VResult::IoError;
    volume.table = &table;
    volume.partition_index = partition_index;
    volume.nodes[0] = {};
    volume.nodes[0].info.name[0] = '/';
    volume.nodes[0].info.directory = true;
    volume.nodes[0].first_cluster = volume.layout.root_cluster;
    volume.node_count = 1;
    volume.ready = true;
    begin_operation(volume);
    uint32_t next = 0;
    bool end = false;
    const auto result = next_cluster(volume, volume.layout.root_cluster, next, end);
    if (result != VResult::Ok || (!end && next == volume.layout.root_cluster)) {
        volume.ready = false;
        volume.table = nullptr;
        volume.node_count = 0;
        return result == VResult::Ok ? VResult::IoError : result;
    }
    return VResult::Ok;
}

Vfs::Result mount(Volume& volume, const char* path) {
    if (volume.mount_id != Vfs::InvalidMount) return VResult::Busy;
    if (check_media(volume) != VResult::Ok) return VResult::DeviceFailed;
    if (!path || (path[0] == '/' && !path[1])) return VResult::InvalidArgument;
    Vfs::MountId id = Vfs::InvalidMount;
    const auto result = Vfs::mount(path, backend_operations, &volume, id);
    if (result == VResult::Ok) volume.mount_id = id;
    return result;
}

Vfs::Result unmount(Volume& volume) {
    if (!volume.mount_id) return VResult::InvalidArgument;
    const auto result = Vfs::unmount(volume.mount_id);
    if (result != VResult::Ok) return result;
    volume.mount_id = Vfs::InvalidMount;
    volume.ready = false;
    volume.table = nullptr;
    volume.node_count = 0;
    volume.visited_count = 0;
    return VResult::Ok;
}

}
