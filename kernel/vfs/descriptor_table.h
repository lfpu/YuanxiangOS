#ifndef YUANXIANGOS_VFS_DESCRIPTOR_TABLE_H
#define YUANXIANGOS_VFS_DESCRIPTOR_TABLE_H

#include "vfs.h"
#include "file_view.h"

namespace YuanxiangOS::Vfs {

constexpr uint32_t MaxProcessFiles = 8;
using Descriptor = uint32_t;
constexpr Descriptor InvalidDescriptor = 0;

// Zero-initializable, fixed-capacity table owned exclusively by one process.
// A descriptor is meaningful only within its owning process's table.
// The VFS handle is never exposed to userspace.
struct DescriptorEntry {
    FileHandle handle;
    Descriptor descriptor;
    uint64_t offset;
};

struct DescriptorTable {
    DescriptorEntry entries[MaxProcessFiles];
    FileView view;
};

// Globally unique positive descriptor tokens for the current boot.
// Exhaustion must fail closed rather than recycle an old token.
Result open_descriptor(DescriptorTable& table, const char* path, Descriptor& descriptor);
DescriptorEntry* resolve_descriptor(DescriptorTable& table, Descriptor descriptor);
Result close_descriptor(DescriptorTable& table, Descriptor descriptor);
Result close_all_descriptors(DescriptorTable& table);
uint32_t descriptor_count(const DescriptorTable& table);

// Trusted kernel configuration only. Existing open descriptors prevent
// changing the view. The root must resolve to an existing directory.
Result configure_file_view(DescriptorTable& table, const char* root);

// Read without committing the cursor. The syscall caller commits only after
// successfully copying all returned bytes into validated user memory.
Result read_descriptor(DescriptorTable& table, Descriptor descriptor, void* destination,
                       uint32_t bytes, uint32_t& transferred);
Result advance_descriptor(DescriptorTable& table, Descriptor descriptor, uint32_t bytes);
Result seek_descriptor(DescriptorTable& table, Descriptor descriptor, uint64_t offset);

}
#endif
