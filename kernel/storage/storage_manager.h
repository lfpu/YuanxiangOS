#ifndef YUANXIANGOS_STORAGE_MANAGER_H
#define YUANXIANGOS_STORAGE_MANAGER_H

#include "block_device.h"
#include "../vfs/vfs.h"

namespace YuanxiangOS::Storage::StorageManager {

// Trusted, serialized kernel main context only. No userspace disk I/O.
// A fixed pool owns both the partition snapshot and its FAT32 backend.
constexpr uint32_t MaxVolumes = 2;
using VolumeId = uint32_t;
constexpr VolumeId InvalidVolume = 0;

enum class State : uint8_t {
    Mounted,
    Failed
};

struct VolumeInfo {
    VolumeId id;
    DeviceId device;
    MediaGeneration generation;
    uint32_t partition_index;
    Vfs::MountId mount_id;
    uint32_t open_files;
    State state;
    char path[Vfs::PathCapacity];
};

// Explicit read-only mount. Performs a fresh partition scan and never writes
// to disk. The parent block device must already enforce read-only access.
Vfs::Result mount_fat32(DeviceId device, uint32_t partition_index,
                        const char* path, VolumeId& id);
// Failed volumes retain their mount and storage until references are closed.
Vfs::Result unmount(VolumeId id);
uint32_t count();
bool inspect(VolumeId id, VolumeInfo& output);
bool enumerate(uint32_t index, VolumeInfo& output);
// Explicit health refresh: no disk reads, allocation or automatic remount.
void refresh();

}
#endif
