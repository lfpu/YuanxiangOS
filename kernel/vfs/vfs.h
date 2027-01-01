#ifndef YUANXIANGOS_VFS_H
#define YUANXIANGOS_VFS_H

#include <stdint.h>

namespace YuanxiangOS::Vfs {

constexpr uint32_t PathCapacity = 256;
constexpr uint32_t NameCapacity = 32;
constexpr uint32_t MaxMounts = 8;
constexpr uint32_t MaxOpenFiles = 64;
constexpr uint32_t MaxReadBytes = 4096;
constexpr uint32_t CachePageBytes = 4096;
constexpr uint32_t CachePageCount = 16;

using MountId = uint32_t;
using FileHandle = uint32_t;
using NodeId = uintptr_t;
constexpr MountId InvalidMount = 0;
constexpr FileHandle InvalidHandle = 0;

enum class Result : uint8_t {
    Ok = 0,
    InvalidArgument,
    NotFound,
    NotDirectory,
    IsDirectory,
    ReadOnly,
    Busy,
    CapacityExceeded,
    InvalidHandle,
    IoError,
    DeviceFailed,
    Unsupported
};

struct NodeInfo {
    char name[NameCapacity];
    uint64_t size;
    bool directory;
};

// Backend node identities are opaque kernel-owned values. A backend must
// retain node identity and context while its mount remains active.
struct Operations {
    Result (*lookup)(void* context, const char* relative_path, NodeId& node, NodeInfo& info);
    Result (*list)(void* context, NodeId directory, uint32_t index, NodeInfo& info, bool& present);
    Result (*read)(void* context, NodeId node, uint64_t offset, void* destination,
                   uint32_t bytes, uint32_t& transferred);
    // Optional backend health check. Must not perform blocking I/O.
    // Called before using cached node metadata or taking EOF fast paths.
    Result (*health)(void* context) = nullptr;
    // Opt in only when file contents, sizes and node identities remain
    // immutable throughout the mount lifetime. Media failure must be
    // reported by health() before cached data can be returned.
    bool immutable_pages = false;
};

struct MountInfo {
    MountId id;
    char path[PathCapacity];
    uint32_t open_files;
    bool read_only;
};

// Serialized kernel context only. No dynamic allocation or IRQ callbacks.
// The initial root mount must remain available for the lifetime of the VFS.
Result mount(const char* path, const Operations& operations, void* context, MountId& id);
Result unmount(MountId id);
uint32_t mount_count();

struct CacheStatistics {
    uint64_t hits;
    uint64_t misses;
    uint64_t fills;
    uint64_t evictions;
    uint64_t invalidations;
    uint64_t bypasses;
    uint32_t resident_pages;
};
CacheStatistics cache_statistics();
// Drop the cached pages of one active mount without changing open handles.
Result invalidate_cache(MountId id);
bool inspect_mount(MountId id, MountInfo& info);

Result stat(const char* path, NodeInfo& info);
Result list(const char* path, uint32_t index, NodeInfo& info, bool& present);
Result open(const char* path, FileHandle& handle);
Result read(FileHandle handle, void* destination, uint32_t bytes, uint32_t& transferred);
Result read_at(FileHandle handle, uint64_t offset, void* destination, uint32_t bytes, uint32_t& transferred);
Result seek(FileHandle handle, uint64_t offset);
Result close(FileHandle handle);

// Stateless compatibility path for existing bounded read-only system queries.
Result read_path(const char* path, uint64_t offset, void* destination,
                 uint32_t bytes, uint32_t& transferred);

}
#endif
