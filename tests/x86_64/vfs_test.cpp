#include "../../kernel/vfs/vfs.h"
#include "../../kernel/vfs/descriptor_table.h"
#include "../../kernel/vfs/path.h"
#include <cassert>
#include <cstring>
#include <cstdio>

namespace V = YuanxiangOS::Vfs;
using V::Result;

struct FakeFs {
    uint8_t base;
    Result response = Result::Ok;
    bool overreport = false;
    bool reenter = false;
    uint32_t reads = 0;
};

static void metadata(V::NodeInfo& info, const char* name, bool directory) {
    info = {};
    std::strcpy(info.name, name);
    info.directory = directory;
    info.size = directory ? 0 : 16;
}

static Result lookup(void*, const char* path, V::NodeId& node, V::NodeInfo& info) {
    using V::Path::equal;
    node = 0;
    if (equal(path, "/")) {
        node = 1;
        metadata(info, "/", true);
    } else if (equal(path, "/file") || equal(path, "/mnt2/file")) {
        node = 2;
        metadata(info, "file", false);
    } else if (equal(path, "/mnt") || equal(path, "/nested") || equal(path, "/mnt2")) {
        node = 3;
        metadata(info, path + 1, true);
    } else if (path[0] == '/' && path[1] == 'd' && path[2] >= '0' && path[2] <= '9' && !path[3]) {
        node = 3;
        metadata(info, path + 1, true);
    } else return Result::NotFound;
    return Result::Ok;
}

static Result list(void*, V::NodeId node, uint32_t index, V::NodeInfo& info, bool& present) {
    present = false;
    if (node == 2) return Result::NotDirectory;
    if (index > 1) return Result::Ok;
    metadata(info, index == 0 ? "file" : "mnt", index != 0);
    present = true;
    return Result::Ok;
}

static Result read(void* context, V::NodeId node, uint64_t offset, void* destination,
                   uint32_t bytes, uint32_t& transferred) {
    auto& fs = *static_cast<FakeFs*>(context);
    transferred = 0;
    assert(node == 2);
    assert(offset <= 16 && bytes <= 16 - offset);
    ++fs.reads;
    if (fs.reenter) {
        V::NodeInfo info{};
        assert(V::stat("/file", info) == Result::Busy);
    }
    if (fs.response != Result::Ok) return fs.response;
    auto* buffer = static_cast<uint8_t*>(destination);
    for (uint32_t i = 0; i < bytes; ++i)
        buffer[i] = static_cast<uint8_t>(fs.base + offset + i);
    transferred = fs.overreport ? bytes + 1 : bytes;
    return Result::Ok;
}

static constexpr V::Operations ops{lookup, list, read};

int main() {
    FakeFs root{10}, child{40}, nested{70};
    V::MountId root_id = 0, child_id = 0, nested_id = 0, invalid = 0;
    V::NodeInfo info{};
    V::MountInfo mount_info{};
    bool present = false;
    uint8_t buffer[32]{};
    uint32_t bytes = 0;
    assert(V::mount_count() == 0);
    assert(V::stat("/", info) == Result::NotFound);
    assert(V::mount("/mnt", ops, &child, invalid) == Result::NotFound);
    assert(V::mount("/", ops, &root, root_id) == Result::Ok);
    assert(root_id != 0 && V::mount_count() == 1);
    assert(V::unmount(root_id) == Result::Busy);
    assert(V::mount("/", ops, &root, invalid) == Result::Busy);
    assert(V::mount("/file", ops, &child, invalid) == Result::NotDirectory);
    assert(V::mount("/missing", ops, &child, invalid) == Result::NotFound);
    assert(V::mount("/mnt", ops, &child, child_id) == Result::Ok);
    assert(V::mount("/MNT/", ops, &child, invalid) == Result::Busy);
    assert(V::mount("/mnt/nested", ops, &nested, nested_id) == Result::Ok);
    assert(V::mount_count() == 3);
    assert(V::unmount(child_id) == Result::Busy);
    assert(V::inspect_mount(child_id, mount_info));
    assert(mount_info.read_only && mount_info.open_files == 0);

    // Longest mount prefix must match complete path components.
    assert(V::read_path("/file", 0, buffer, 4, bytes) == Result::Ok && bytes == 4 && buffer[0] == 10);
    assert(V::read_path("/MNT/file", 0, buffer, 4, bytes) == Result::Ok && bytes == 4 && buffer[0] == 40);
    assert(V::read_path("/mnt/nested/file", 0, buffer, 4, bytes) == Result::Ok && bytes == 4 && buffer[0] == 70);
    assert(V::read_path("/mnt2/file", 0, buffer, 4, bytes) == Result::Ok && bytes == 4 && buffer[0] == 10);
    assert(V::stat("/MNT/", info) == Result::Ok && info.directory);
    assert(V::stat("/file", info) == Result::Ok && info.size == 16 && !info.directory);
    assert(V::stat("/missing", info) == Result::NotFound);
    assert(V::list("/", 0, info, present) == Result::Ok && present && !info.directory);
    assert(V::list("/", 1, info, present) == Result::Ok && present && info.directory);
    assert(V::list("/", UINT32_MAX, info, present) == Result::Ok && !present);
    assert(V::list("/file", 0, info, present) == Result::NotDirectory);
    const char* invalid_paths[] = {nullptr, "", "file", "//", "/mnt//file", "/./file", "/mnt/../file", "/mnt\\file", "/abcdefghijklmnopqrstuvwxyz123456"};
    for (const auto* path : invalid_paths)
        assert(V::stat(path, info) == Result::InvalidArgument);
    char oversized[V::PathCapacity + 1];
    std::memset(oversized, 'a', sizeof(oversized));
    oversized[0] = '/';
    oversized[sizeof(oversized) - 1] = 0;
    assert(V::stat(oversized, info) == Result::InvalidArgument);

    V::FileHandle first = 0, second = 0, replacement = 0;
    assert(V::open("/mnt", first) == Result::IsDirectory && first == 0);
    assert(V::open("/mnt/file", first) == Result::Ok);
    assert(V::open("/mnt/file", second) == Result::Ok && first != second);
    assert(V::inspect_mount(child_id, mount_info) && mount_info.open_files == 2);
    assert(V::read(first, buffer, 3, bytes) == Result::Ok && bytes == 3 && buffer[0] == 40);
    assert(V::read(second, buffer, 2, bytes) == Result::Ok && bytes == 2 && buffer[0] == 40);
    assert(V::read_at(first, 10, buffer, 2, bytes) == Result::Ok && bytes == 2 && buffer[0] == 50);
    assert(V::read(first, buffer, 2, bytes) == Result::Ok && bytes == 2 && buffer[0] == 43);
    assert(V::seek(first, 15) == Result::Ok);
    assert(V::read(first, buffer, sizeof(buffer), bytes) == Result::Ok && bytes == 1 && buffer[0] == 55);
    const auto previous_reads = child.reads;
    assert(V::read(first, buffer, sizeof(buffer), bytes) == Result::Ok && bytes == 0);
    assert(child.reads == previous_reads);
    assert(V::seek(first, 17) == Result::InvalidArgument);
    assert(V::read_at(first, UINT64_MAX, buffer, 4, bytes) == Result::Ok && bytes == 0);
    assert(V::read_at(first, 0, nullptr, 1, bytes) == Result::InvalidArgument);
    assert(V::read_at(first, 0, buffer, V::MaxReadBytes + 1, bytes) == Result::InvalidArgument);
    assert(V::read_at(first, 0, nullptr, 0, bytes) == Result::Ok && bytes == 0);
    assert(V::seek(first, 0) == Result::Ok);
    child.response = Result::DeviceFailed;
    assert(V::read(first, buffer, 4, bytes) == Result::DeviceFailed && bytes == 0);
    child.response = Result::Ok;
    child.overreport = true;
    assert(V::read(first, buffer, 4, bytes) == Result::IoError && bytes == 0);
    child.overreport = false;
    child.reenter = true;
    assert(V::read(first, buffer, 4, bytes) == Result::Ok && bytes == 4 && buffer[0] == 40);
    child.reenter = false;

    // Closing a handle must invalidate its generation without affecting peers.
    assert(V::unmount(child_id) == Result::Busy);
    assert(V::close(first) == Result::Ok);
    assert(V::close(first) == Result::InvalidHandle);
    assert(V::read(first, buffer, 1, bytes) == Result::InvalidHandle && bytes == 0);
    assert(V::open("/mnt/file", replacement) == Result::Ok && replacement != first);
    assert(V::seek(first, 0) == Result::InvalidHandle);
    assert(V::read(second, buffer, 1, bytes) == Result::Ok && bytes == 1 && buffer[0] == 42);
    assert(V::close(second) == Result::Ok);
    assert(V::close(replacement) == Result::Ok);
    assert(V::inspect_mount(child_id, mount_info) && mount_info.open_files == 0);
    assert(V::unmount(child_id) == Result::Busy);
    assert(V::unmount(nested_id) == Result::Ok);
    assert(V::unmount(child_id) == Result::Ok);
    assert(!V::inspect_mount(child_id, mount_info));
    assert(V::unmount(child_id) == Result::InvalidArgument);
    assert(V::mount_count() == 1);
    assert(V::stat("/mnt/file", info) == Result::NotFound);
    V::MountId remounted = 0;
    assert(V::mount("/mnt", ops, &child, remounted) == Result::Ok && remounted != child_id);
    assert(V::unmount(remounted) == Result::Ok);

    // Fixed-capacity exhaustion must preserve all existing resources.
    V::FileHandle handles[V::MaxOpenFiles]{};
    for (uint32_t i = 0; i < V::MaxOpenFiles; ++i)
        assert(V::open("/file", handles[i]) == Result::Ok);
    V::FileHandle overflow = 0;
    assert(V::open("/file", overflow) == Result::CapacityExceeded && overflow == 0);
    assert(V::inspect_mount(root_id, mount_info) && mount_info.open_files == V::MaxOpenFiles);
    for (const auto handle : handles)
        assert(V::close(handle) == Result::Ok);
    assert(V::inspect_mount(root_id, mount_info) && mount_info.open_files == 0);

    V::MountId mounted[V::MaxMounts - 1]{};
    for (uint32_t i = 0; i < V::MaxMounts - 1; ++i) {
        char path[] = "/d0";
        path[2] = static_cast<char>('0' + i);
        assert(V::mount(path, ops, &child, mounted[i]) == Result::Ok);
    }
    assert(V::mount_count() == V::MaxMounts);
    assert(V::mount("/d9", ops, &child, invalid) == Result::CapacityExceeded && invalid == 0);
    for (const auto id : mounted)
        assert(V::unmount(id) == Result::Ok);
    assert(V::mount_count() == 1);
    assert(V::read_path("/file", 0, buffer, 1, bytes) == Result::Ok && bytes == 1 && buffer[0] == 10);
    assert(V::unmount(root_id) == Result::Busy);
    // Independent process descriptor tables must reject foreign tokens.
    V::DescriptorTable owner_a{}, owner_b{};
    V::Descriptor fd_a = 0, fd_b = 0;
    assert(V::open_descriptor(owner_a, "/file", fd_a) == Result::Ok);
    assert(V::open_descriptor(owner_b, "/file", fd_b) == Result::Ok);
    assert(fd_a != fd_b);
    assert(V::read_descriptor(owner_b, fd_a, buffer, 4, bytes) == Result::InvalidHandle);
    assert(V::seek_descriptor(owner_a, fd_b, 0) == Result::InvalidHandle);
    assert(V::close_descriptor(owner_b, fd_a) == Result::InvalidHandle);
    assert(V::read_descriptor(owner_a, fd_a, buffer, 4, bytes) == Result::Ok && bytes == 4 && buffer[0] == 10);
    // An uncommitted read must not advance the descriptor cursor.
    assert(V::read_descriptor(owner_a, fd_a, buffer, 4, bytes) == Result::Ok && buffer[0] == 10);
    assert(V::advance_descriptor(owner_a, fd_a, bytes) == Result::Ok);
    assert(V::read_descriptor(owner_a, fd_a, buffer, 2, bytes) == Result::Ok && buffer[0] == 14);
    assert(V::read_descriptor(owner_b, fd_b, buffer, 2, bytes) == Result::Ok && buffer[0] == 10);
    assert(V::seek_descriptor(owner_a, fd_a, 17) == Result::InvalidArgument);
    assert(V::resolve_descriptor(owner_a, fd_a)->offset == 4);
    for (uint32_t i = 1; i < V::MaxProcessFiles; ++i) {
        V::Descriptor descriptor = 0;
        assert(V::open_descriptor(owner_a, "/file", descriptor) == Result::Ok);
    }
    V::Descriptor denied = 0;
    assert(V::open_descriptor(owner_a, "/file", denied) == Result::CapacityExceeded && denied == 0);
    assert(V::descriptor_count(owner_a) == V::MaxProcessFiles);
    assert(V::close_all_descriptors(owner_a) == Result::Ok);
    assert(V::descriptor_count(owner_a) == 0);
    assert(V::close_all_descriptors(owner_a) == Result::Ok);
    assert(V::read_descriptor(owner_a, fd_a, buffer, 1, bytes) == Result::InvalidHandle);
    assert(V::inspect_mount(root_id, mount_info) && mount_info.open_files == 1);
    assert(V::close_all_descriptors(owner_b) == Result::Ok);
    V::DescriptorTable recycled{};
    V::Descriptor fresh = 0;
    assert(V::open_descriptor(recycled, "/file", fresh) == Result::Ok);
    assert(fresh != fd_a && fresh != fd_b);
    assert(V::close_descriptor(recycled, fd_a) == Result::InvalidHandle);
    assert(V::close_all_descriptors(recycled) == Result::Ok);
    assert(V::inspect_mount(root_id, mount_info) && mount_info.open_files == 0);
    std::puts("[PASS] VFS path, mount lifecycle, nested routing, handle generation, bounded reads, backend failures and capacity tests");
    std::puts("[PASS] Process descriptor ownership, cursor commit, capacity, stale token rejection and cleanup");
    return 0;
}
