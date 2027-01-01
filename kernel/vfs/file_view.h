#ifndef YUANXIANGOS_VFS_FILE_VIEW_H
#define YUANXIANGOS_VFS_FILE_VIEW_H

#include "path.h"

namespace YuanxiangOS::Vfs {

// Zero initialization preserves the existing global root view.
// A restricted view is configured only by trusted kernel code.
// This is path-prefix confinement, not an independent mount namespace.
struct FileView {
    char root[PathCapacity];
};

inline Result resolve_view_path(const FileView& view, const char* input,
                                char (&output)[PathCapacity]) {
    output[0] = 0;
    char normalized[PathCapacity]{};
    if (!Path::normalize(input, normalized)) return Result::InvalidArgument;
    char root[PathCapacity]{};
    if (!Path::normalize(view.root[0] ? view.root : "/", root))
        return Result::InvalidArgument;
    const uint32_t root_length = Path::length(root);
    const uint32_t path_length = Path::length(normalized);
    if (root_length == 1) {
        for (uint32_t i = 0; i <= path_length; ++i) output[i] = normalized[i];
        return Result::Ok;
    }
    if (path_length == 1) {
        for (uint32_t i = 0; i <= root_length; ++i) output[i] = root[i];
        return Result::Ok;
    }
    if (root_length + path_length >= PathCapacity) return Result::InvalidArgument;
    for (uint32_t i = 0; i < root_length; ++i) output[i] = root[i];
    for (uint32_t i = 0; i <= path_length; ++i) output[root_length + i] = normalized[i];
    return Result::Ok;
}

inline Result stat_view(const FileView& view, const char* path, NodeInfo& info) {
    info = {};
    char resolved[PathCapacity];
    const auto result = resolve_view_path(view, path, resolved);
    if (result != Result::Ok) return result;
    return Vfs::stat(resolved, info);
}

inline Result list_view(const FileView& view, const char* path, uint32_t index,
                        NodeInfo& info, bool& present) {
    info = {};
    present = false;
    char resolved[PathCapacity];
    const auto result = resolve_view_path(view, path, resolved);
    if (result != Result::Ok) return result;
    return Vfs::list(resolved, index, info, present);
}

inline Result read_view(const FileView& view, const char* path, uint64_t offset,
                        void* destination, uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    char resolved[PathCapacity];
    const auto result = resolve_view_path(view, path, resolved);
    if (result != Result::Ok) return result;
    return Vfs::read_path(resolved, offset, destination, bytes, transferred);
}

inline Result open_view(const FileView& view, const char* path, FileHandle& handle) {
    handle = InvalidHandle;
    char resolved[PathCapacity];
    const auto result = resolve_view_path(view, path, resolved);
    if (result != Result::Ok) return result;
    return Vfs::open(resolved, handle);
}

} // namespace YuanxiangOS::Vfs
#endif
