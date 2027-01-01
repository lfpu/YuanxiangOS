#ifndef YUANXIANGOS_PERSISTENT_STORE_H
#define YUANXIANGOS_PERSISTENT_STORE_H

#include "block_device.h"
#include "persistent_layout.h"

namespace YuanxiangOS::Storage::Persistent {

// Trusted serialized main context only. One owner per reserved disk region.
// This is a bounded transaction store, not a general-purpose filesystem.
enum class Status : uint8_t {
    Ok = 0,
    InvalidArgument,
    Unformatted,
    Corrupt,
    ReadOnly,
    Unsupported,
    Busy,
    DeviceFailed,
    IoError,
    CapacityExceeded,
    RecoveryRequired
};

struct Store {
    DeviceId device;
    MediaGeneration generation;
    uint64_t first_lba;
    uint64_t sequence;
    uint32_t active_slot;
    uint32_t length;
    bool ready;
    bool failed;
    bool busy;
    bool read_only;
    uint8_t payload[MaxPayloadBytes];
    uint8_t staging[MaxPayloadBytes];
    uint8_t header[SectorSize];
};

// Opens an existing region. Never writes or automatically initializes it.
Status open(Store& store, DeviceId device, uint64_t first_lba);
// Explicit initialization permitted only when the entire region is zero.
Status initialize_blank(Store& store, DeviceId device, uint64_t first_lba);
// Atomically replace the complete bounded payload under the Flush contract.
Status commit(Store& store, const void* data, uint32_t length);
// Read the last confirmed payload. Failed or stale stores reject all reads.
Status read(Store& store, uint32_t offset, void* destination,
            uint32_t capacity, uint32_t& transferred);
void close(Store& store);

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
// Acceptance-only interruption hook. Never compiled into the default kernel.
// Called after a successful device Flush, before the next transaction step.
using BarrierHook = void (*)(uint32_t barrier, uint64_t sequence);
void set_barrier_hook(BarrierHook hook);
#endif

}
#endif
