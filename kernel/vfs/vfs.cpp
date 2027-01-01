#include "vfs.h"
#include "path.h"
#include "page_cache.h"

namespace YuanxiangOS::Vfs {
namespace {

struct MountSlot {
    MountInfo info;
    Operations operations;
    void* context;
    bool active;
};

struct OpenSlot {
    MountId mount;
    NodeId node;
    uint64_t size;
    uint64_t offset;
    uint32_t generation;
    bool active;
    bool retired;
};

PageCache::Cache page_cache;
MountSlot mounts[MaxMounts]{};
OpenSlot files[MaxOpenFiles]{};
MountId next_mount = 1;
bool busy = false;

struct Guard {
    bool acquired;
    Guard() : acquired(!busy) { if (acquired) busy = true; }
    ~Guard() { if (acquired) busy = false; }
};

MountSlot* find_mount(MountId id) {
    if (!id) return nullptr;
    for (auto& slot : mounts)
        if (slot.active && slot.info.id == id) return &slot;
    return nullptr;
}

MountSlot* resolve_mount(const char* path) {
    MountSlot* result = nullptr;
    uint32_t best = 0;
    for (auto& slot : mounts) {
        if (!slot.active || !Path::contains(slot.info.path, path)) continue;
        const uint32_t length = Path::length(slot.info.path);
        if (length > best) {
            result = &slot;
            best = length;
        }
    }
    return result;
}

const char* relative_path(const MountSlot& mount, const char* path) {
    const uint32_t length = Path::length(mount.info.path);
    if (length == 1) return path;
    return path[length] ? path + length : "/";
}

bool valid_info(const NodeInfo& info) {
    for (uint32_t i = 0; i < NameCapacity; ++i)
        if (!info.name[i]) return i != 0;
    return false;
}

Result check_health(const MountSlot& mount) {
    const auto result = mount.operations.health ? mount.operations.health(mount.context) : Result::Ok;
    if (result != Result::Ok) page_cache.invalidate(mount.info.id);
    return result;
}

Result lookup(const char* path, MountSlot*& mount, NodeId& node, NodeInfo& info) {
    info = {};
    node = 0;
    char normalized[PathCapacity]{};
    if (!Path::normalize(path, normalized)) return Result::InvalidArgument;
    mount = resolve_mount(normalized);
    if (!mount) return Result::NotFound;
    const auto health = check_health(*mount);
    if (health != Result::Ok) return health;
    const auto result = mount->operations.lookup(mount->context,
        relative_path(*mount, normalized), node, info);
    if (result != Result::Ok) return result;
    if (!node || !valid_info(info)) return Result::IoError;
    return Result::Ok;
}

OpenSlot* find_file(FileHandle handle) {
    const uint32_t index = handle & 0xffu;
    if (!index || index > MaxOpenFiles) return nullptr;
    auto& slot = files[index - 1];
    if (!slot.active || slot.generation != (handle >> 8)) return nullptr;
    return &slot;
}

void release_file(OpenSlot& slot) {
    slot.active = false;
    slot.mount = InvalidMount;
    slot.node = 0;
    slot.offset = 0;
    slot.size = 0;
    if (slot.generation == 0xffffffu) slot.retired = true;
    else ++slot.generation;
}

Result read_node(MountSlot& mount, NodeId node, uint64_t size, uint64_t offset,
                 void* destination, uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    if ((!destination && bytes) || bytes > MaxReadBytes) return Result::InvalidArgument;
    const auto health = check_health(mount);
    if (health != Result::Ok) return health;
    if (!bytes || offset >= size) return Result::Ok;
    const uint64_t available = size - offset;
    if (bytes > available) bytes = static_cast<uint32_t>(available);
    if (mount.operations.immutable_pages) {
        // A bounded request spans at most two pages. Stage the complete
        // result before copying to the caller to preserve error semantics.
        static_assert(MaxReadBytes <= CachePageBytes);
        static uint8_t staging[MaxReadBytes];
        uint32_t completed = 0;
        bool fallback = false;
        while (completed < bytes) {
            const uint64_t position = offset + completed;
            const uint64_t base = position - position % CachePageBytes;
            const PageCache::Page* page = nullptr;
            const auto result = page_cache.get(mount.info.id, node, size, base,
                                               mount.operations, mount.context, page);
            if (result != Result::Ok || !page) {
                const auto current = check_health(mount);
                // Preserve the original I/O error when a failed page fill
                // also transitions the backend into a sticky failed state.
                // Subsequent requests will observe the failed health state.
                if (current != Result::Ok) {
                    page_cache.invalidate(mount.info.id);
                    return result != Result::Ok ? result : current;
                }
                if (result == Result::DeviceFailed) {
                    page_cache.invalidate(mount.info.id);
                    return result;
                }
                // A speculative page fill may fail outside the requested
                // range. Retry the original range without caching it.
                fallback = true;
                break;
            }
            const uint32_t begin = static_cast<uint32_t>(position - base);
            if (begin >= page->length) return Result::IoError;
            uint32_t count = page->length - begin;
            if (count > bytes - completed) count = bytes - completed;
            for (uint32_t i = 0; i < count; ++i)
                staging[completed + i] = page->data[begin + i];
            completed += count;
        }
        if (!fallback) {
            const auto current = check_health(mount);
            if (current != Result::Ok) return current;
            auto* output = static_cast<uint8_t*>(destination);
            for (uint32_t i = 0; i < completed; ++i) output[i] = staging[i];
            transferred = completed;
            return Result::Ok;
        }
    }
    page_cache.bypass();
    uint32_t actual = 0;
    const auto result = mount.operations.read(mount.context, node, offset,
                                               destination, bytes, actual);
    if (result != Result::Ok) return result;
    if (actual > bytes) return Result::IoError;
    transferred = actual;
    return Result::Ok;
}

}

Result mount(const char* path, const Operations& operations, void* context, MountId& id) {
    id = InvalidMount;
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    char normalized[PathCapacity]{};
    if (!Path::normalize(path, normalized) || !operations.lookup ||
        !operations.list || !operations.read) return Result::InvalidArgument;
    const bool root = normalized[0] == '/' && !normalized[1];
    MountSlot* available = nullptr;
    bool root_present = false;
    for (auto& slot : mounts) {
        if (!slot.active) {
            if (!available) available = &slot;
            continue;
        }
        if (Path::equal(slot.info.path, normalized)) return Result::Busy;
        if (Path::equal(slot.info.path, "/")) root_present = true;
    }
    if (!root && !root_present) return Result::NotFound;
    if (!available || !next_mount) return Result::CapacityExceeded;
    if (!root) {
        MountSlot* parent = nullptr;
        NodeId target = 0;
        NodeInfo target_info{};
        const auto result = lookup(normalized, parent, target, target_info);
        if (result != Result::Ok) return result;
        if (!target_info.directory) return Result::NotDirectory;
        // Do not insert a mount above an existing nested mount.
        for (const auto& slot : mounts)
            if (slot.active && Path::contains(normalized, slot.info.path)) return Result::Busy;
    }
    NodeId backend_root = 0;
    NodeInfo backend_info{};
    if (operations.health) {
        const auto health = operations.health(context);
        if (health != Result::Ok) return health;
    }
    const auto result = operations.lookup(context, "/", backend_root, backend_info);
    if (result != Result::Ok) return result;
    if (!backend_root || !valid_info(backend_info)) return Result::IoError;
    if (!backend_info.directory) return Result::NotDirectory;
    available->info = {};
    available->info.id = next_mount++;
    available->info.read_only = true;
    for (uint32_t i = 0; i <= Path::length(normalized); ++i)
        available->info.path[i] = normalized[i];
    available->operations = operations;
    available->context = context;
    available->active = true;
    id = available->info.id;
    return Result::Ok;
}

Result unmount(MountId id) {
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    auto* slot = find_mount(id);
    if (!slot) return Result::InvalidArgument;
    if (Path::equal(slot->info.path, "/") || slot->info.open_files) return Result::Busy;
    for (const auto& other : mounts) {
        if (other.active && other.info.id != id &&
            Path::contains(slot->info.path, other.info.path)) return Result::Busy;
    }
    page_cache.invalidate(id);
    *slot = {};
    return Result::Ok;
}

CacheStatistics cache_statistics() {
    return page_cache.statistics();
}

Result invalidate_cache(MountId id) {
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    if (!find_mount(id)) return Result::InvalidArgument;
    page_cache.invalidate(id);
    return Result::Ok;
}

uint32_t mount_count() {
    uint32_t count = 0;
    for (const auto& slot : mounts) if (slot.active) ++count;
    return count;
}

bool inspect_mount(MountId id, MountInfo& info) {
    info = {};
    const auto* slot = find_mount(id);
    if (!slot) return false;
    info = slot->info;
    return true;
}

Result stat(const char* path, NodeInfo& info) {
    info = {};
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    MountSlot* mount = nullptr;
    NodeId node = 0;
    NodeInfo candidate{};
    const auto result = lookup(path, mount, node, candidate);
    if (result == Result::Ok) info = candidate;
    return result;
}

Result list(const char* path, uint32_t index, NodeInfo& info, bool& present) {
    info = {};
    present = false;
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    MountSlot* mount = nullptr;
    NodeId node = 0;
    NodeInfo directory{};
    auto result = lookup(path, mount, node, directory);
    if (result != Result::Ok) return result;
    if (!directory.directory) return Result::NotDirectory;
    NodeInfo candidate{};
    bool found = false;
    result = mount->operations.list(mount->context, node, index, candidate, found);
    if (result != Result::Ok) return result;
    if (!found) return Result::Ok;
    if (!valid_info(candidate)) return Result::IoError;
    info = candidate;
    present = true;
    return Result::Ok;
}

Result open(const char* path, FileHandle& handle) {
    handle = InvalidHandle;
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    MountSlot* mount = nullptr;
    NodeId node = 0;
    NodeInfo info{};
    const auto result = lookup(path, mount, node, info);
    if (result != Result::Ok) return result;
    if (info.directory) return Result::IsDirectory;
    for (uint32_t i = 0; i < MaxOpenFiles; ++i) {
        auto& slot = files[i];
        if (slot.active || slot.retired) continue;
        if (!slot.generation) slot.generation = 1;
        slot.mount = mount->info.id;
        slot.node = node;
        slot.size = info.size;
        slot.offset = 0;
        slot.active = true;
        ++mount->info.open_files;
        handle = (slot.generation << 8) | (i + 1);
        return Result::Ok;
    }
    return Result::CapacityExceeded;
}

Result read_path(const char* path, uint64_t offset, void* destination,
                 uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    if ((!destination && bytes) || bytes > MaxReadBytes) return Result::InvalidArgument;
    MountSlot* mount = nullptr;
    NodeId node = 0;
    NodeInfo info{};
    const auto result = lookup(path, mount, node, info);
    if (result != Result::Ok) return result;
    if (info.directory) return Result::IsDirectory;
    return read_node(*mount, node, info.size, offset, destination, bytes, transferred);
}

Result read(FileHandle handle, void* destination, uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    auto* slot = find_file(handle);
    if (!slot) return Result::InvalidHandle;
    auto* mount = find_mount(slot->mount);
    if (!mount) return Result::DeviceFailed;
    const auto result = read_node(*mount, slot->node, slot->size, slot->offset,
                                  destination, bytes, transferred);
    if (result == Result::Ok) slot->offset += transferred;
    return result;
}

Result read_at(FileHandle handle, uint64_t offset, void* destination,
               uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    auto* slot = find_file(handle);
    if (!slot) return Result::InvalidHandle;
    auto* mount = find_mount(slot->mount);
    if (!mount) return Result::DeviceFailed;
    // Positioned reads never modify the sequential file cursor.
    return read_node(*mount, slot->node, slot->size, offset,
                     destination, bytes, transferred);
}

Result seek(FileHandle handle, uint64_t offset) {
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    auto* slot = find_file(handle);
    if (!slot) return Result::InvalidHandle;
    const auto* mount = find_mount(slot->mount);
    if (!mount) return Result::DeviceFailed;
    const auto health = check_health(*mount);
    if (health != Result::Ok) return health;
    if (offset > slot->size) return Result::InvalidArgument;
    slot->offset = offset;
    return Result::Ok;
}

Result close(FileHandle handle) {
    Guard guard;
    if (!guard.acquired) return Result::Busy;
    auto* slot = find_file(handle);
    if (!slot) return Result::InvalidHandle;
    auto* mount = find_mount(slot->mount);
    if (!mount || !mount->info.open_files) return Result::IoError;
    --mount->info.open_files;
    release_file(*slot);
    return Result::Ok;
}

}
