#ifndef YUANXIANGOS_PERSISTENT_FILES_H
#define YUANXIANGOS_PERSISTENT_FILES_H

#include "persistent_store.h"
#include "persistent_files_layout.h"

namespace YuanxiangOS::Storage::PersistentFiles {

// Trusted serialized kernel context only. Each volume owns its transaction
// store exclusively. No dynamic allocation, IRQ access or userspace buffers.
enum class Status : uint8_t {
    Ok = 0,
    InvalidArgument,
    NotFound,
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

struct FileInfo {
    char name[NameCapacity];
    uint32_t length;
};

struct Capacity {
    uint32_t files;
    uint32_t max_files;
    uint32_t used_bytes;
    uint32_t free_bytes;
    uint32_t max_bytes;
};

// Zero-initialize before first use. Fields are implementation-owned and must
// not be modified by callers. Keep this object in stable kernel storage.
// Caller input/output buffers and name strings must not alias Volume storage.
struct Volume {
    Persistent::Store store;
    Directory directory;
    uint32_t image_length;
    bool ready;
    bool failed;
    bool busy;
    uint8_t image[MaxImageBytes];
    uint8_t candidate[MaxImageBytes];
};

// Open never writes. An empty transaction payload is not a formatted directory.
Status open(Volume& volume, DeviceId device, uint64_t first_lba);

// Explicitly initialize only a blank transaction region or a valid empty
// transaction store. Never overwrite an existing or corrupt directory.
Status initialize_blank(Volume& volume, DeviceId device, uint64_t first_lba);
void close(Volume& volume);

// All access checks the underlying media generation before using metadata.
Status stat(Volume& volume, const char* name, FileInfo& info);
Status list(Volume& volume, uint32_t index, FileInfo& info, bool& present);
Status inspect_capacity(Volume& volume, Capacity& capacity);
Status read(Volume& volume, const char* name, uint32_t offset,
            void* destination, uint32_t capacity, uint32_t& transferred);

// Atomically create or replace a complete file. Zero-length files are valid.
Status replace(Volume& volume, const char* name, const void* data, uint32_t length);

// Append to an existing file only. Missing files return NotFound.
Status append(Volume& volume, const char* name, const void* data, uint32_t length);

// Atomically delete an existing file and reclaim its metadata and data space.
Status remove(Volume& volume, const char* name);

} // namespace YuanxiangOS::Storage::PersistentFiles
#endif
