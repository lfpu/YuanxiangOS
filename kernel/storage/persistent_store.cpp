#include "persistent_store.h"
#include "update_fixture_store_policy.h"

namespace YuanxiangOS::Storage::Persistent {
namespace {

static_assert(RegionSectors == RegionPolicy::Sectors);
static_assert(SectorSize == SectorBytes);

// One live owner for the reserved disposable write region.
Store* owner = nullptr;

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
BarrierHook barrier_hook = nullptr;
#endif

struct Guard {
    Store& store;
    bool acquired;
    explicit Guard(Store& value) : store(value), acquired(!value.busy) {
        if (acquired) store.busy = true;
    }
    ~Guard() { if (acquired) store.busy = false; }
};

Status translate(Result result) {
    switch (result) {
        case Result::Ok: return Status::Ok;
        case Result::InvalidArgument:
        case Result::OutOfRange: return Status::InvalidArgument;
        case Result::ReadOnly: return Status::ReadOnly;
        case Result::Unsupported: return Status::Unsupported;
        case Result::Busy: return Status::Busy;
        case Result::NoDevice:
        case Result::DeviceFailed: return Status::DeviceFailed;
        case Result::Timeout:
        case Result::IoError: return Status::IoError;
    }
    return Status::IoError;
}

void clear_state(Store& store) {
    store.device = InvalidDevice;
    store.generation = InvalidGeneration;
    store.first_lba = 0;
    store.sequence = 0;
    store.active_slot = 0;
    store.length = 0;
    store.ready = false;
    store.failed = false;
    store.read_only = true;
    for (auto& byte : store.payload) byte = 0;
    for (auto& byte : store.staging) byte = 0;
    for (auto& byte : store.header) byte = 0;
}

Status bind(Store& store, DeviceId device, uint64_t first_lba) {
    if (owner && owner != &store) return Status::Busy;
    if (store.ready && !store.failed) return Status::Busy;
    clear_state(store);
    if (owner == &store) owner = nullptr;
    if (!device || first_lba != RegionPolicy::First)
        return Status::InvalidArgument;
    DeviceInfo info{};
    if (!BlockDevice::inspect(device, info) || !info.online ||
        info.generation == InvalidGeneration) return Status::DeviceFailed;
    if (info.geometry.sector_count != RegionPolicy::Capacity ||
        info.geometry.sector_bytes != SectorSize ||
        !E::valid_range(first_lba, RegionSectors, info.geometry.sector_count))
        return Status::Unsupported;
    const auto signature = BlockDevice::read(device, RegionPolicy::SignatureSector,
                                             1, store.header, sizeof(store.header));
    if (signature != Result::Ok) return translate(signature);
    if (!RegionPolicy::valid_signature(store.header, sizeof(store.header)))
        return Status::Unsupported;
    store.device = device;
    store.generation = info.generation;
    store.first_lba = first_lba;
    store.read_only = info.geometry.read_only;
    if (!store.read_only && !info.geometry.flush_supported) return Status::Unsupported;
    if (!BlockDevice::media_current(device, store.generation)) return Status::DeviceFailed;
    return Status::Ok;
}

Status health(Store& store) {
    if (owner != &store || !store.ready || store.failed)
        return Status::RecoveryRequired;
    if (!BlockDevice::media_current(store.device, store.generation)) {
        store.failed = true;
        return Status::DeviceFailed;
    }
    return Status::Ok;
}

Status read_sector(Store& store, uint32_t relative, uint8_t* output) {
    if (relative >= RegionSectors) return Status::InvalidArgument;
    if (!BlockDevice::media_current(store.device, store.generation))
        return Status::DeviceFailed;
    return translate(BlockDevice::read(store.device, store.first_lba + relative,
                                       1, output, SectorSize));
}

Status write_sector(Store& store, uint32_t relative, const uint8_t* input) {
    if (relative >= RegionSectors ||
        !RegionPolicy::permits(RegionPolicy::Capacity, store.first_lba + relative, 1))
        return Status::InvalidArgument;
    if (!BlockDevice::media_current(store.device, store.generation))
        return Status::DeviceFailed;
    return translate(BlockDevice::write(store.device, store.first_lba + relative,
                                        1, input, SectorSize));
}

Status flush(Store& store) {
    if (!BlockDevice::media_current(store.device, store.generation))
        return Status::DeviceFailed;
    return translate(BlockDevice::flush(store.device));
}

Status load_slot(Store& store, uint32_t slot, Commit& record, bool& valid,
                 bool& zero_header, uint8_t* data) {
    valid = false;
    zero_header = false;
    record = {};
    const uint32_t base = slot_offset(slot);
    auto status = read_sector(store, base, store.header);
    if (status != Status::Ok) return status;
    zero_header = blank(store.header);
    if (!decode_commit(store.header, record)) return Status::Ok;
    // An I/O failure must not be interpreted as an invalid commit.
    for (uint32_t i = 0; i < PayloadSectors; ++i) {
        status = read_sector(store, base + 1 + i, data + i * SectorSize);
        if (status != Status::Ok) return status;
    }
    valid = crc32(data, record.length) == record.payload_crc &&
            E::zero(data + record.length, MaxPayloadBytes - record.length);
    return Status::Ok;
}

Status failed_commit(Store& store, Status status) {
    store.failed = true;
    return status;
}

Status commit_staged(Store& store, uint32_t length) {
    if (store.sequence == UINT64_MAX) return Status::CapacityExceeded;
    const uint32_t target = store.sequence ? (store.active_slot ^ 1u) : 0u;
    const uint32_t base = slot_offset(target);
    const Commit record{store.sequence + 1, length, crc32(store.staging, length)};

    // Barrier 1: invalidate the inactive slot before changing its payload.
    for (auto& byte : store.header) byte = 0;
    auto status = write_sector(store, base, store.header);
    if (status != Status::Ok) return failed_commit(store, status);
    status = flush(store);
    if (status != Status::Ok) return failed_commit(store, status);

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
    if (barrier_hook) barrier_hook(1, record.sequence);
#endif

    // Barrier 2: persist the complete payload before publishing its header.
    for (uint32_t i = 0; i < PayloadSectors; ++i) {
        status = write_sector(store, base + 1 + i, store.staging + i * SectorSize);
        if (status != Status::Ok) return failed_commit(store, status);
    }
    status = flush(store);
    if (status != Status::Ok) return failed_commit(store, status);

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
    if (barrier_hook) barrier_hook(2, record.sequence);
#endif

    // Barrier 3: publish and persist the new commit record.
    if (!encode_commit(store.header, record))
        return failed_commit(store, Status::InvalidArgument);
    status = write_sector(store, base, store.header);
    if (status != Status::Ok) return failed_commit(store, status);
    status = flush(store);
    if (status != Status::Ok) return failed_commit(store, status);
    if (!BlockDevice::media_current(store.device, store.generation))
        return failed_commit(store, Status::DeviceFailed);

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
    if (barrier_hook) barrier_hook(3, record.sequence);
#endif

    // Publish the in-memory snapshot only after the final successful Flush.
    for (uint32_t i = 0; i < MaxPayloadBytes; ++i)
        store.payload[i] = store.staging[i];
    store.sequence = record.sequence;
    store.active_slot = target;
    store.length = length;
    return Status::Ok;
}

} // namespace

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
void set_barrier_hook(BarrierHook hook) {
    barrier_hook = hook;
}
#endif

Status open(Store& store, DeviceId device, uint64_t first_lba) {
    Guard guard(store);
    if (!guard.acquired) return Status::Busy;
    auto status = bind(store, device, first_lba);
    if (status != Status::Ok) return status;
    Commit a{}, b{};
    bool valid_a = false, valid_b = false;
    bool blank_a = false, blank_b = false;
    status = load_slot(store, 0, a, valid_a, blank_a, store.payload);
    if (status != Status::Ok) return status;
    status = load_slot(store, 1, b, valid_b, blank_b, store.staging);
    if (status != Status::Ok) return status;
    if (!valid_a && !valid_b) {
        if (!blank_a || !blank_b) return Status::Corrupt;
        // Blank headers alone do not establish that a region is unformatted.
        for (uint32_t i = 0; i < RegionSectors; ++i) {
            status = read_sector(store, i, store.header);
            if (status != Status::Ok) return status;
            if (!blank(store.header)) return Status::Corrupt;
        }
        return Status::Unformatted;
    }
    if (valid_a && valid_b && a.sequence == b.sequence)
        return Status::Corrupt;
    const bool choose_b = valid_b && (!valid_a || b.sequence > a.sequence);
    const auto& selected = choose_b ? b : a;
    if (choose_b) {
        for (uint32_t i = 0; i < MaxPayloadBytes; ++i)
            store.payload[i] = store.staging[i];
    }
    if (!BlockDevice::media_current(device, store.generation))
        return Status::DeviceFailed;
    store.sequence = selected.sequence;
    store.length = selected.length;
    store.active_slot = choose_b ? 1u : 0u;
    store.ready = true;
    owner = &store;
    return Status::Ok;
}

Status initialize_blank(Store& store, DeviceId device, uint64_t first_lba) {
    Guard guard(store);
    if (!guard.acquired) return Status::Busy;
    auto status = bind(store, device, first_lba);
    if (status != Status::Ok) return status;
    if (store.read_only) return Status::ReadOnly;
    // Explicit initialization never destroys nonblank or damaged media.
    for (uint32_t i = 0; i < RegionSectors; ++i) {
        status = read_sector(store, i, store.header);
        if (status != Status::Ok) return status;
        if (!blank(store.header)) return Status::Corrupt;
    }
    store.ready = true;
    owner = &store;
    return commit_staged(store, 0);
}

Status commit(Store& store, const void* data, uint32_t length) {
    Guard guard(store);
    if (!guard.acquired) return Status::Busy;
    if (length > MaxPayloadBytes) return Status::CapacityExceeded;
    if (!data && length) return Status::InvalidArgument;
    const auto status = health(store);
    if (status != Status::Ok) return status;
    if (store.read_only) return Status::ReadOnly;
    if (store.sequence == UINT64_MAX) return Status::CapacityExceeded;
    const auto* input = static_cast<const uint8_t*>(data);
    for (uint32_t i = 0; i < length; ++i)
        store.staging[i] = input[i];
    for (uint32_t i = length; i < MaxPayloadBytes; ++i)
        store.staging[i] = 0;
    return commit_staged(store, length);
}

Status read(Store& store, uint32_t offset, void* destination,
            uint32_t capacity, uint32_t& transferred) {
    transferred = 0;
    Guard guard(store);
    if (!guard.acquired) return Status::Busy;
    if (!destination && capacity) return Status::InvalidArgument;
    const auto status = health(store);
    if (status != Status::Ok) return status;
    if (offset > store.length) return Status::InvalidArgument;
    uint32_t count = store.length - offset;
    if (count > capacity) count = capacity;
    auto* output = static_cast<uint8_t*>(destination);
    for (uint32_t i = 0; i < count; ++i)
        output[i] = store.payload[offset + i];
    transferred = count;
    return Status::Ok;
}

void close(Store& store) {
    Guard guard(store);
    if (!guard.acquired) return;
    if (owner == &store) owner = nullptr;
    clear_state(store);
}

} // namespace YuanxiangOS::Storage::Persistent
