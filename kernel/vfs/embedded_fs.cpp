#include "embedded_fs.h"
#include "../fs.h"

namespace YuanxiangOS::Vfs::EmbeddedFs {
namespace {
MountId root_mount = InvalidMount;

bool copy_info(const FS::Entry& entry, NodeInfo& output) {
    output = {};
    if (!entry.name) return false;
    uint32_t length = 0;
    while (length < NameCapacity && entry.name[length]) ++length;
    if (!length || length >= NameCapacity) return false;
    for (uint32_t i = 0; i <= length; ++i) output.name[i] = entry.name[i];
    output.size = entry.size;
    output.directory = entry.is_directory;
    return true;
}

Result lookup(void*, const char* path, NodeId& node, NodeInfo& output) {
    node = 0;
    output = {};
    const auto* entry = FS::find(path);
    if (!entry) return Result::NotFound;
    if (!copy_info(*entry, output)) return Result::IoError;
    node = reinterpret_cast<NodeId>(entry);
    return Result::Ok;
}

Result list(void*, NodeId directory, uint32_t index, NodeInfo& output, bool& present) {
    output = {};
    present = false;
    if (!directory) return Result::InvalidArgument;
    const auto* entry = reinterpret_cast<const FS::Entry*>(directory);
    if (!entry->is_directory) return Result::NotDirectory;
    if (index >= entry->child_count) return Result::Ok;
    if (!entry->children || !copy_info(entry->children[index], output)) return Result::IoError;
    present = true;
    return Result::Ok;
}

Result read(void*, NodeId node, uint64_t offset, void* destination,
            uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    if (!node || (!destination && bytes)) return Result::InvalidArgument;
    const auto* entry = reinterpret_cast<const FS::Entry*>(node);
    if (entry->is_directory) return Result::IsDirectory;
    if (!bytes || offset >= entry->size) return Result::Ok;
    if (!entry->data) return Result::IoError;
    FS::Handle handle{entry, static_cast<uint32_t>(offset)};
    transferred = FS::read(&handle, destination, bytes);
    return Result::Ok;
}

constexpr Operations operations{lookup, list, read};
}

bool initialize() {
    if (root_mount != InvalidMount) {
        MountInfo info{};
        return inspect_mount(root_mount, info);
    }
    return Vfs::mount("/", operations, nullptr, root_mount) == Result::Ok;
}

}
