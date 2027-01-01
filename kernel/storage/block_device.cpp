#include "block_device.h"

namespace YuanxiangOS::Storage::BlockDevice {
namespace {
struct Slot {
    DeviceInfo info;
    Operations operations;
    void* context;
    bool busy;
    bool attached;
};
Slot registry[MaxBlockDevices]{};
uint32_t registered = 0;

Slot* find(DeviceId id) {
    if (!id || id > registered) return nullptr;
    return &registry[id - 1];
}

bool equal_name(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

Result validate(Slot* slot, uint64_t lba, uint32_t sectors,
                const void* buffer, uint32_t bytes, bool writing) {
    if (!slot) return Result::NoDevice;
    if (!buffer || !sectors) return Result::InvalidArgument;
    const auto& geometry = slot->info.geometry;
    if (sectors > geometry.max_transfer_sectors ||
        uint64_t(sectors) * geometry.sector_bytes > bytes) return Result::InvalidArgument;
    // Subtraction avoids overflow in lba + sectors.
    if (lba >= geometry.sector_count || uint64_t(sectors) > geometry.sector_count - lba)
        return Result::OutOfRange;
    if (writing && geometry.read_only) return Result::ReadOnly;
    if (slot->busy) return Result::Busy;
    if (!slot->attached || !slot->operations.ready(slot->context)) return Result::DeviceFailed;
    return Result::Ok;
}
}

DeviceId register_device(const char* name, const Geometry& geometry,
                         const Operations& operations, void* context) {
    if (!name || !*name || registered >= MaxBlockDevices || !geometry.sector_count ||
        geometry.sector_bytes != SectorBytes || !geometry.max_transfer_sectors ||
        geometry.max_transfer_sectors > MaxTransferSectors ||
        !operations.ready || !operations.read ||
        (!geometry.read_only && !operations.write) ||
        (geometry.flush_supported && !operations.flush)) return InvalidDevice;
    uint32_t length = 0;
    while (length < sizeof(DeviceInfo::name) && name[length]) ++length;
    if (length == sizeof(DeviceInfo::name)) return InvalidDevice;
    for (uint32_t i = 0; i < registered; ++i)
        if (equal_name(registry[i].info.name, name)) return InvalidDevice;
    auto& slot = registry[registered];
    slot.info.id = registered + 1;
    slot.info.generation = 1;
    slot.info.geometry = geometry;
    for (uint32_t i = 0; i <= length; ++i) slot.info.name[i] = name[i];
    slot.operations = operations;
    slot.context = context;
    slot.info.online = operations.ready(context);
    slot.busy = false;
    slot.attached = true;
    ++registered;
    return slot.info.id;
}

namespace {
bool same_owner(const Slot& slot, const Operations& owner, void* context) {
    return slot.context == context && slot.operations.ready == owner.ready &&
           slot.operations.read == owner.read && slot.operations.write == owner.write &&
           slot.operations.flush == owner.flush;
}

bool same_geometry(const Geometry& a, const Geometry& b) {
    return a.sector_count == b.sector_count && a.sector_bytes == b.sector_bytes &&
           a.max_transfer_sectors == b.max_transfer_sectors && a.read_only == b.read_only &&
           a.flush_supported == b.flush_supported;
}
}

bool detach(DeviceId id, const Operations& owner, void* context) {
    auto* slot = find(id);
    if (!slot || slot->busy || !same_owner(*slot, owner, context)) return false;
    if (slot->attached) {
        // Invalidate the attachment before the owner releases hardware resources.
        // Retire on exhaustion instead of allowing an old generation to recur.
        if (slot->info.generation == UINT64_MAX)
            slot->info.generation = InvalidGeneration;
        else if (slot->info.generation != InvalidGeneration)
            ++slot->info.generation;
    }
    slot->attached = false;
    slot->info.online = false;
    return true;
}

bool reattach(DeviceId id, const Geometry& geometry, const Operations& owner, void* context) {
    auto* slot = find(id);
    if (!slot || slot->busy || slot->attached ||
        slot->info.generation == InvalidGeneration || !same_owner(*slot, owner, context) ||
        !same_geometry(slot->info.geometry, geometry) || !owner.ready(context)) return false;
    slot->attached = true;
    slot->info.online = true;
    return true;
}

uint32_t count() { return registered; }

bool inspect(DeviceId id, DeviceInfo& output) {
    auto* slot = find(id);
    if (!slot) return false;
    output = slot->info;
    output.online = slot->attached && slot->operations.ready(slot->context);
    return true;
}

bool media_current(DeviceId id, MediaGeneration generation) {
    DeviceInfo info{};
    return generation != InvalidGeneration && inspect(id, info) &&
           info.online && info.generation == generation;
}

bool enumerate(uint32_t index, DeviceInfo& output) {
    return index < registered && inspect(index + 1, output);
}

Result read(DeviceId id, uint64_t lba, uint32_t sectors, void* destination, uint32_t buffer_bytes) {
    auto* slot = find(id);
    const auto result = validate(slot, lba, sectors, destination, buffer_bytes, false);
    if (result != Result::Ok) return result;
    slot->busy = true;
    const auto completed = slot->operations.read(slot->context, lba, sectors, destination);
    slot->busy = false;
    return completed;
}

Result write(DeviceId id, uint64_t lba, uint32_t sectors, const void* source, uint32_t buffer_bytes) {
    auto* slot = find(id);
    const auto result = validate(slot, lba, sectors, source, buffer_bytes, true);
    if (result != Result::Ok) return result;
    if (!slot->operations.write) return Result::Unsupported;
    slot->busy = true;
    const auto completed = slot->operations.write(slot->context, lba, sectors, source);
    slot->busy = false;
    return completed;
}

Result flush(DeviceId id) {
    auto* slot = find(id);
    if (!slot) return Result::NoDevice;
    if (slot->info.geometry.read_only) return Result::ReadOnly;
    if (!slot->info.geometry.flush_supported || !slot->operations.flush) return Result::Unsupported;
    if (slot->busy) return Result::Busy;
    if (!slot->attached || !slot->operations.ready(slot->context)) return Result::DeviceFailed;
    slot->busy = true;
    const auto completed = slot->operations.flush(slot->context);
    slot->busy = false;
    return completed;
}

}
