#ifndef YUANXIANGOS_VFS_PAGE_CACHE_H
#define YUANXIANGOS_VFS_PAGE_CACHE_H

#include "vfs.h"

namespace YuanxiangOS::Vfs::PageCache {

struct Page {
    MountId mount;
    NodeId node;
    uint64_t offset;
    uint64_t file_size;
    uint32_t length;
    bool valid;
    uint8_t data[CachePageBytes];
};

// Fixed 64 KiB data budget, plus bounded metadata and a private fill buffer.
// Serialized VFS context only. No allocation, dirty pages or writeback.
class Cache {
    Page pages_[CachePageCount]{};
    uint8_t staging_[CachePageBytes]{};
    CacheStatistics counters_{};
    uint32_t victim_ = 0;

    static void increment(uint64_t& value) {
        if (value != UINT64_MAX) ++value;
    }

public:
    CacheStatistics statistics() const { return counters_; }
    void bypass() { increment(counters_.bypasses); }

    void invalidate(MountId mount) {
        for (auto& page : pages_) {
            if (!page.valid || page.mount != mount) continue;
            page.valid = false;
            --counters_.resident_pages;
            increment(counters_.invalidations);
            for (auto& byte : page.data) byte = 0;
        }
    }

    // Caller must validate backend health before consulting cached pages.
    // A page is published only after a complete successful backend read.
    // A short speculative page fill is not cached: the caller must fall back
    // to the original requested range to preserve partial-read semantics.
    Result get(MountId mount, NodeId node, uint64_t size, uint64_t offset,
               const Operations& operations, void* context, const Page*& output) {
        output = nullptr;
        if (!mount || !node || offset >= size || offset % CachePageBytes ||
            !operations.read || !operations.immutable_pages) return Result::InvalidArgument;
        for (const auto& page : pages_) {
            if (page.valid && page.mount == mount && page.node == node &&
                page.offset == offset && page.file_size == size) {
                increment(counters_.hits);
                output = &page;
                return Result::Ok;
            }
        }
        increment(counters_.misses);
        const uint64_t remaining = size - offset;
        const uint32_t expected = remaining < CachePageBytes ?
                                  static_cast<uint32_t>(remaining) : CachePageBytes;
        uint32_t actual = 0;
        const auto result = operations.read(context, node, offset, staging_, expected, actual);
        if (result != Result::Ok) return result;
        if (actual > expected) return Result::IoError;
        if (actual != expected) return Result::Ok;
        if (operations.health) {
            const auto health = operations.health(context);
            if (health != Result::Ok) {
                invalidate(mount);
                return health;
            }
        }
        Page* target = nullptr;
        for (auto& page : pages_) {
            if (!page.valid) { target = &page; break; }
        }
        if (!target) {
            target = &pages_[victim_];
            victim_ = (victim_ + 1) % CachePageCount;
            increment(counters_.evictions);
        } else ++counters_.resident_pages;
        target->mount = mount;
        target->node = node;
        target->offset = offset;
        target->file_size = size;
        target->length = expected;
        for (uint32_t i = 0; i < expected; ++i) target->data[i] = staging_[i];
        for (uint32_t i = expected; i < CachePageBytes; ++i) target->data[i] = 0;
        target->valid = true;
        increment(counters_.fills);
        output = target;
        return Result::Ok;
    }
};

} // namespace YuanxiangOS::Vfs::PageCache
#endif
