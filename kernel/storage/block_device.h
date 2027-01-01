#ifndef YUANXIANGOS_STORAGE_BLOCK_DEVICE_H
#define YUANXIANGOS_STORAGE_BLOCK_DEVICE_H

#include <stdint.h>

namespace YuanxiangOS::Storage {

constexpr uint32_t SectorBytes = 512;
constexpr uint32_t MaxBlockDevices = 16;
constexpr uint32_t MaxTransferSectors = 8;
using DeviceId = uint32_t;
constexpr DeviceId InvalidDevice = 0;
using MediaGeneration = uint64_t;
constexpr MediaGeneration InvalidGeneration = 0;

enum class Result : uint8_t {
    Ok = 0,
    InvalidArgument,
    NoDevice,
    OutOfRange,
    ReadOnly,
    Unsupported,
    Busy,
    IoError,
    Timeout,
    DeviceFailed
};

struct Geometry {
    uint64_t sector_count;
    uint32_t sector_bytes;
    uint32_t max_transfer_sectors;
    bool read_only;
    bool flush_supported;
};

struct Operations {
    bool (*ready)(void* context);
    Result (*read)(void* context, uint64_t lba, uint32_t count, void* destination);
    Result (*write)(void* context, uint64_t lba, uint32_t count, const void* source);
    Result (*flush)(void* context);
};

struct DeviceInfo {
    DeviceId id;
    char name[32];
    Geometry geometry;
    bool online;
    // Identifies the current attachment epoch, not the physical media identity.
    MediaGeneration generation;
};

// Kernel main context only. IDs are stable for the current boot and are
// not reused. This interface does not provide userspace access or hotplug.
namespace BlockDevice {
    DeviceId register_device(const char* name, const Geometry& geometry,
                             const Operations& operations, void* context);
    // Explicitly take an existing backend offline without recycling its ID.
// The caller owns the backend and must stop outstanding hardware DMA.
// These operations are restricted to the trusted kernel main context.
bool detach(DeviceId id, const Operations& owner, void* context);
// Reattach the same backend and unchanged geometry to its original slot.
// Media replacement and dynamic geometry changes are not supported.
bool reattach(DeviceId id, const Geometry& geometry, const Operations& owner, void* context);
uint32_t count();
    bool inspect(DeviceId id, DeviceInfo& output);
// A detached or retired attachment must never validate an old snapshot.
bool media_current(DeviceId id, MediaGeneration generation);
    bool enumerate(uint32_t index, DeviceInfo& output);
    Result read(DeviceId id, uint64_t lba, uint32_t sectors, void* destination, uint32_t buffer_bytes);
    Result write(DeviceId id, uint64_t lba, uint32_t sectors, const void* source, uint32_t buffer_bytes);
    Result flush(DeviceId id);
}

}
#endif
