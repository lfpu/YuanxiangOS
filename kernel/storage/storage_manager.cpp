#include "storage_manager.h"
#include "fat32.h"
#include "partition_table.h"
#include "../vfs/path.h"

namespace YuanxiangOS::Storage::StorageManager {
namespace {
namespace P = PartitionTable;
namespace F = Fat32;
namespace V = YuanxiangOS::Vfs;
using VResult = V::Result;

struct Slot {
    VolumeId id;
    P::Table table;
    F::Volume volume;
    bool active;
};

Slot slots[MaxVolumes]{};
VolumeId next_id = 1;
bool busy = false;

struct Guard {
    bool acquired;
    Guard() : acquired(!busy) { if (acquired) busy = true; }
    ~Guard() { if (acquired) busy = false; }
};

Slot* find(VolumeId id) {
    if (!id) return nullptr;
    for (auto& slot : slots)
        if (slot.active && slot.id == id) return &slot;
    return nullptr;
}

void release(Slot& slot) {
    // No VFS callback may retain this context at this point.
    slot.id = InvalidVolume;
    slot.active = false;
    slot.volume.ready = false;
    slot.volume.failed = false;
    slot.volume.table = nullptr;
    slot.volume.mount_id = V::InvalidMount;
    slot.volume.node_count = 0;
    slot.volume.visited_count = 0;
    slot.table = {};
}

void refresh_slot(Slot& slot) {
    if (slot.active && !P::media_current(slot.table))
        slot.volume.failed = true;
}

VResult scan_error(P::ScanResult status, Result io) {
    switch (status) {
        case P::ScanResult::Ok: return VResult::Ok;
        case P::ScanResult::NoTable: return VResult::NotFound;
        case P::ScanResult::InvalidArgument: return VResult::InvalidArgument;
        case P::ScanResult::Unsupported: return VResult::Unsupported;
        case P::ScanResult::CapacityExceeded: return VResult::CapacityExceeded;
        case P::ScanResult::IoFailure:
            if (io == Result::Busy) return VResult::Busy;
            if (io == Result::NoDevice || io == Result::DeviceFailed)
                return VResult::DeviceFailed;
            return VResult::IoError;
        case P::ScanResult::InvalidTable: return VResult::IoError;
    }
    return VResult::IoError;
}

bool inspect_slot(Slot& slot, VolumeInfo& output) {
    refresh_slot(slot);
    V::MountInfo mount{};
    if (!V::inspect_mount(slot.volume.mount_id, mount)) {
        slot.volume.failed = true;
        return false;
    }
    output.id = slot.id;
    output.device = slot.table.device;
    output.generation = slot.table.generation;
    output.partition_index = slot.volume.partition_index;
    output.mount_id = mount.id;
    output.open_files = mount.open_files;
    output.state = slot.volume.failed ? State::Failed : State::Mounted;
    for (uint32_t i = 0; i < V::PathCapacity; ++i)
        output.path[i] = mount.path[i];
    return true;
}
}

VResult mount_fat32(DeviceId device, uint32_t partition_index,
                     const char* path, VolumeId& id) {
    id = InvalidVolume;
    Guard guard;
    if (!guard.acquired) return VResult::Busy;
    char normalized[V::PathCapacity];
    if (!device || !partition_index || !V::Path::normalize(path, normalized) ||
        (normalized[0] == '/' && !normalized[1])) return VResult::InvalidArgument;
    DeviceInfo info{};
    if (!BlockDevice::inspect(device, info) || !info.online)
        return VResult::DeviceFailed;
    if (!info.geometry.read_only) return VResult::Unsupported;
    Slot* available = nullptr;
    for (auto& slot : slots) {
        if (!slot.active) {
            if (!available) available = &slot;
            continue;
        }
        refresh_slot(slot);
        // Do not mount the same partition twice, even across a failed epoch.
        // Its previous references must be released first.
        if (slot.table.device == device && slot.volume.partition_index == partition_index)
            return VResult::Busy;
    }
    if (!available || !next_id) return VResult::CapacityExceeded;
    Result io = Result::Ok;
    const auto scanned = P::scan(device, available->table, io);
    if (scanned != P::ScanResult::Ok) {
        release(*available);
        return scan_error(scanned, io);
    }
    auto status = F::initialize(available->volume, available->table, partition_index);
    if (status == VResult::Ok)
        status = F::mount(available->volume, normalized);
    if (status != VResult::Ok) {
        release(*available);
        return status;
    }
    available->id = next_id++;
    available->active = true;
    id = available->id;
    return VResult::Ok;
}

VResult unmount(VolumeId id) {
    Guard guard;
    if (!guard.acquired) return VResult::Busy;
    auto* slot = find(id);
    if (!slot) return VResult::InvalidHandle;
    const auto status = F::unmount(slot->volume);
    if (status != VResult::Ok) return status;
    release(*slot);
    return VResult::Ok;
}

uint32_t count() {
    uint32_t result = 0;
    for (const auto& slot : slots) if (slot.active) ++result;
    return result;
}

bool inspect(VolumeId id, VolumeInfo& output) {
    output = {};
    Guard guard;
    if (!guard.acquired) return false;
    auto* slot = find(id);
    return slot && inspect_slot(*slot, output);
}

bool enumerate(uint32_t index, VolumeInfo& output) {
    output = {};
    Guard guard;
    if (!guard.acquired) return false;
    for (auto& slot : slots) {
        if (!slot.active) continue;
        if (!index) return inspect_slot(slot, output);
        --index;
    }
    return false;
}

void refresh() {
    Guard guard;
    if (!guard.acquired) return;
    for (auto& slot : slots) refresh_slot(slot);
}

}
