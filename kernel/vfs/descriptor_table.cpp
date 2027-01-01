#include "descriptor_table.h"

namespace YuanxiangOS::Vfs {
namespace {
// Serialized single-BSP context, matching the current VFS contract.
Descriptor next_descriptor = 1;
constexpr Descriptor MaxDescriptor = 0x7fffffffu;
}

DescriptorEntry* resolve_descriptor(DescriptorTable& table, Descriptor descriptor) {
    if (!descriptor || descriptor > MaxDescriptor) return nullptr;
    for (auto& entry : table.entries)
        if (entry.handle && entry.descriptor == descriptor) return &entry;
    return nullptr;
}

uint32_t descriptor_count(const DescriptorTable& table) {
    uint32_t count = 0;
    for (const auto& entry : table.entries)
        if (entry.handle) ++count;
    return count;
}

Result configure_file_view(DescriptorTable& table, const char* root) {
    if (descriptor_count(table)) return Result::Busy;
    FileView candidate{};
    if (!Path::normalize(root, candidate.root)) return Result::InvalidArgument;
    NodeInfo info{};
    const auto result = Vfs::stat(candidate.root, info);
    if (result != Result::Ok) return result;
    if (!info.directory) return Result::NotDirectory;
    table.view = candidate;
    return Result::Ok;
}

Result open_descriptor(DescriptorTable& table, const char* path, Descriptor& descriptor) {
    descriptor = InvalidDescriptor;
    if (next_descriptor > MaxDescriptor) return Result::CapacityExceeded;
    DescriptorEntry* available = nullptr;
    for (auto& entry : table.entries) {
        if (!entry.handle) { available = &entry; break; }
    }
    if (!available) return Result::CapacityExceeded;
    FileHandle handle = InvalidHandle;
    const auto result = open_view(table.view, path, handle);
    if (result != Result::Ok) return result;
    *available = {handle, next_descriptor++, 0};
    descriptor = available->descriptor;
    return Result::Ok;
}

Result close_descriptor(DescriptorTable& table, Descriptor descriptor) {
    auto* entry = resolve_descriptor(table, descriptor);
    if (!entry) return Result::InvalidHandle;
    const auto result = Vfs::close(entry->handle);
    if (result == Result::Ok) *entry = {};
    return result;
}

Result close_all_descriptors(DescriptorTable& table) {
    Result failure = Result::Ok;
    for (auto& entry : table.entries) {
        if (!entry.handle) continue;
        const auto result = Vfs::close(entry.handle);
        if (result == Result::Ok) entry = {};
        else if (failure == Result::Ok) failure = result;
    }
    return failure;
}

Result read_descriptor(DescriptorTable& table, Descriptor descriptor, void* destination,
                       uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    auto* entry = resolve_descriptor(table, descriptor);
    if (!entry) return Result::InvalidHandle;
    return Vfs::read_at(entry->handle, entry->offset, destination, bytes, transferred);
}

Result seek_descriptor(DescriptorTable& table, Descriptor descriptor, uint64_t offset) {
    auto* entry = resolve_descriptor(table, descriptor);
    if (!entry) return Result::InvalidHandle;
    const auto result = Vfs::seek(entry->handle, offset);
    if (result == Result::Ok) entry->offset = offset;
    return result;
}

Result advance_descriptor(DescriptorTable& table, Descriptor descriptor, uint32_t bytes) {
    auto* entry = resolve_descriptor(table, descriptor);
    if (!entry) return Result::InvalidHandle;
    if (bytes > MaxReadBytes || entry->offset > UINT64_MAX - bytes)
        return Result::InvalidArgument;
    return seek_descriptor(table, descriptor, entry->offset + bytes);
}

}
