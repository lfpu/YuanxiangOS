#include "../../kernel/vfs/vfs.h"
#include "../../kernel/vfs/path.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace V = YuanxiangOS::Vfs;
using V::Result;
constexpr uint64_t FileBytes = V::CachePageBytes * 20ULL + 123;

struct Backend {
    uint8_t seed;
    bool online = true;
    bool short_read = false;
    bool overreport = false;
    bool fail_after_read = false;
    uint64_t error_offset = UINT64_MAX;
    uint32_t reads = 0;
};

static uint8_t pattern(const Backend& backend, V::NodeId node, uint64_t offset) {
    return static_cast<uint8_t>(backend.seed + node * 13 + offset * 29 + (offset >> 12));
}

static Result lookup(void*, const char* path, V::NodeId& node, V::NodeInfo& info) {
    info = {};
    node = 0;
    if (V::Path::equal(path, "/")) {
        node = 1;
        std::strcpy(info.name, "/");
        info.directory = true;
    } else if (V::Path::equal(path, "/mnt") || V::Path::equal(path, "/other")) {
        node = 4;
        std::strcpy(info.name, path + 1);
        info.directory = true;
    } else if (V::Path::equal(path, "/file") || V::Path::equal(path, "/second")) {
        node = V::Path::equal(path, "/file") ? 2 : 3;
        std::strcpy(info.name, path + 1);
        info.size = FileBytes;
    } else return Result::NotFound;
    return Result::Ok;
}

static Result list(void*, V::NodeId, uint32_t, V::NodeInfo& info, bool& present) {
    info = {};
    present = false;
    return Result::Ok;
}

static Result health(void* context) {
    return static_cast<Backend*>(context)->online ? Result::Ok : Result::DeviceFailed;
}

static Result read(void* context, V::NodeId node, uint64_t offset, void* destination,
                   uint32_t bytes, uint32_t& transferred) {
    auto& backend = *static_cast<Backend*>(context);
    transferred = 0;
    ++backend.reads;
    assert(node == 2 || node == 3);
    assert(offset <= FileBytes && bytes <= FileBytes - offset);
    if (!backend.online) return Result::DeviceFailed;
    if (backend.error_offset >= offset && backend.error_offset - offset < bytes)
        return Result::IoError;
    const uint32_t count = backend.short_read && bytes > 1 ? bytes / 2 : bytes;
    auto* output = static_cast<uint8_t*>(destination);
    for (uint32_t i = 0; i < count; ++i) output[i] = pattern(backend, node, offset + i);
    transferred = backend.overreport ? bytes + 1 : count;
    if (backend.fail_after_read) backend.online = false;
    return Result::Ok;
}

static constexpr V::Operations cached{lookup, list, read, health, true};
static constexpr V::Operations uncached{lookup, list, read, health, false};
static uint8_t buffer[V::MaxReadBytes];

static void expect_read(const char* path, const Backend& backend, V::NodeId node,
                        uint64_t offset, uint32_t requested, uint32_t expected) {
    uint32_t transferred = 99;
    std::memset(buffer, 0xcc, sizeof(buffer));
    assert(V::read_path(path, offset, buffer, requested, transferred) == Result::Ok);
    assert(transferred == expected);
    for (uint32_t i = 0; i < expected; ++i)
        assert(buffer[i] == pattern(backend, node, offset + i));
    for (uint32_t i = expected; i < sizeof(buffer); ++i) assert(buffer[i] == 0xcc);
}

static void test_hits_and_isolation(Backend& root, Backend& child, V::MountId child_id) {
    expect_read("/file", root, 2, 10, 32, 32);
    expect_read("/file", root, 2, 10, 32, 32);
    assert(root.reads == 2); // Non-opted-in backend is never cached.
    expect_read("/mnt/file", child, 2, 10, 32, 32);
    assert(child.reads == 1);
    expect_read("/mnt/file", child, 2, 100, 32, 32);
    assert(child.reads == 1);
    expect_read("/mnt/file", child, 2, V::CachePageBytes - 16, 64, 64);
    assert(child.reads == 2);
    expect_read("/mnt/file", child, 2, V::CachePageBytes - 16, 64, 64);
    assert(child.reads == 2);
    expect_read("/mnt/second", child, 3, 10, 32, 32);
    assert(child.reads == 3);
    expect_read("/mnt/file", child, 2, FileBytes - 20, 100, 20);
    assert(child.reads == 4);
    expect_read("/mnt/file", child, 2, FileBytes, 100, 0);
    assert(child.reads == 4);
    const auto stats = V::cache_statistics();
    assert(stats.hits == 4 && stats.misses == 4 && stats.fills == 4);
    assert(stats.resident_pages == 4 && stats.bypasses == 2);

    V::FileHandle first = 0, second = 0;
    assert(V::open("/mnt/file", first) == Result::Ok);
    assert(V::open("/mnt/file", second) == Result::Ok);
    uint32_t transferred = 0;
    assert(V::read(first, buffer, 10, transferred) == Result::Ok && transferred == 10);
    assert(buffer[0] == pattern(child, 2, 0));
    assert(V::read(second, buffer, 3, transferred) == Result::Ok && transferred == 3);
    assert(buffer[0] == pattern(child, 2, 0));
    assert(V::read(first, buffer, 4, transferred) == Result::Ok && transferred == 4);
    assert(buffer[0] == pattern(child, 2, 10) && child.reads == 4);
    assert(V::invalidate_cache(child_id) == Result::Ok);
    assert(V::cache_statistics().resident_pages == 0);
    assert(V::read(first, buffer, 4, transferred) == Result::Ok && transferred == 4);
    assert(buffer[0] == pattern(child, 2, 14) && child.reads == 5);
    assert(V::close(first) == Result::Ok && V::close(second) == Result::Ok);
    std::puts("[PASS] Page cache opt-in, shared hits, cross-page reads, node identity, EOF and independent cursors");
}

static void test_replacement(Backend& child, V::MountId child_id) {
    assert(V::invalidate_cache(child_id) == Result::Ok);
    const auto before = V::cache_statistics();
    const auto reads = child.reads;
    for (uint32_t i = 0; i < V::CachePageCount + 1; ++i)
        expect_read("/mnt/file", child, 2, uint64_t(i) * V::CachePageBytes, 1, 1);
    const auto full = V::cache_statistics();
    assert(full.resident_pages == V::CachePageCount);
    assert(full.fills - before.fills == V::CachePageCount + 1);
    assert(full.evictions - before.evictions == 1);
    assert(child.reads - reads == V::CachePageCount + 1);
    expect_read("/mnt/file", child, 2, 0, 1, 1);
    assert(child.reads - reads == V::CachePageCount + 2);
    assert(V::cache_statistics().evictions - before.evictions == 2);
    assert(V::invalidate_cache(child_id) == Result::Ok);
    assert(V::cache_statistics().resident_pages == 0);
    std::puts("[PASS] Page cache fixed capacity, deterministic replacement and explicit invalidation");
}

static void test_failure_and_fallback(Backend& child, V::MountId child_id) {
    uint32_t transferred = 99;
    child.short_read = true;
    const auto before = V::cache_statistics();
    const auto reads = child.reads;
    expect_read("/mnt/file", child, 2, 100, 32, 16);
    assert(child.reads == reads + 2);
    assert(V::cache_statistics().fills == before.fills);
    assert(V::cache_statistics().resident_pages == 0);
    child.short_read = false;

    // Failure outside the requested range must not break a valid small read.
    child.error_offset = 2000;
    expect_read("/mnt/file", child, 2, 100, 32, 32);
    assert(V::cache_statistics().resident_pages == 0);
    std::memset(buffer, 0xcc, sizeof(buffer));
    assert(V::read_path("/mnt/file", 1990, buffer, 32, transferred) == Result::IoError);
    assert(transferred == 0);
    for (auto byte : buffer) assert(byte == 0xcc);
    child.error_offset = UINT64_MAX;

    child.overreport = true;
    assert(V::read_path("/mnt/file", 0, buffer, 32, transferred) == Result::IoError);
    assert(transferred == 0 && V::cache_statistics().resident_pages == 0);
    child.overreport = false;
    expect_read("/mnt/file", child, 2, 0, 32, 32);
    assert(V::cache_statistics().resident_pages == 1);

    // Loss of media during a cross-page fill must invalidate earlier hits
    // and must not expose the partially assembled request to the caller.
    child.fail_after_read = true;
    std::memset(buffer, 0xcc, sizeof(buffer));
    assert(V::read_path("/mnt/file", V::CachePageBytes - 16, buffer, 32, transferred) == Result::DeviceFailed);
    assert(transferred == 0 && V::cache_statistics().resident_pages == 0);
    for (auto byte : buffer) assert(byte == 0xcc);
    child.fail_after_read = false;
    child.online = true;
    expect_read("/mnt/file", child, 2, 0, 32, 32);
    V::FileHandle handle = 0;
    assert(V::open("/mnt/file", handle) == Result::Ok);
    child.online = false;
    const auto failed_reads = child.reads;
    assert(V::read(handle, buffer, 32, transferred) == Result::DeviceFailed && transferred == 0);
    assert(V::read_at(handle, FileBytes, nullptr, 0, transferred) == Result::DeviceFailed);
    assert(V::seek(handle, 0) == Result::DeviceFailed);
    assert(child.reads == failed_reads && V::cache_statistics().resident_pages == 0);
    assert(V::close(handle) == Result::Ok);
    child.online = true;
    assert(V::invalidate_cache(child_id) == Result::Ok);
    std::puts("[PASS] Page cache short-read fallback, speculative error isolation, overreport rejection and media failure");
}

static void test_mount_lifecycle(Backend& child, V::MountId child_id) {
    Backend other{170};
    V::MountId other_id = 0;
    assert(V::mount("/other", cached, &other, other_id) == Result::Ok);
    expect_read("/mnt/file", child, 2, 0, 32, 32);
    expect_read("/other/file", other, 2, 0, 32, 32);
    assert(V::cache_statistics().resident_pages == 2);
    assert(V::unmount(child_id) == Result::Ok);
    assert(V::cache_statistics().resident_pages == 1);
    assert(V::invalidate_cache(child_id) == Result::InvalidArgument);
    child.seed = 200;
    V::MountId replacement = 0;
    assert(V::mount("/mnt", cached, &child, replacement) == Result::Ok);
    assert(replacement != child_id);
    const auto reads = child.reads;
    expect_read("/mnt/file", child, 2, 0, 32, 32);
    assert(child.reads == reads + 1);
    expect_read("/other/file", other, 2, 0, 32, 32);
    assert(other.reads == 1);
    assert(V::unmount(replacement) == Result::Ok);
    assert(V::unmount(other_id) == Result::Ok);
    assert(V::cache_statistics().resident_pages == 0);
    std::puts("[PASS] Page cache mount identity isolation and remount invalidation");
}

int main() {
    Backend root{10};
    Backend child{40};
    V::MountId root_id = 0, child_id = 0;
    assert(V::mount("/", uncached, &root, root_id) == Result::Ok);
    assert(V::mount("/mnt", cached, &child, child_id) == Result::Ok);
    test_hits_and_isolation(root, child, child_id);
    test_replacement(child, child_id);
    test_failure_and_fallback(child, child_id);
    test_mount_lifecycle(child, child_id);
    assert(V::mount_count() == 1);
    assert(V::cache_statistics().resident_pages == 0);
    std::puts("[PASS] VFS read-only page cache acceptance");
    return 0;
}
