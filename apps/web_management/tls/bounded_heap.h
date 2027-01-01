#ifndef YUANXIANGOS_TLS_BOUNDED_HEAP_H
#define YUANXIANGOS_TLS_BOUNDED_HEAP_H

#include <stddef.h>
#include <stdint.h>

namespace YuanxiangOS::Web::TLS {

// Single-threaded service-local allocator. No kernel heap access.
// Fixed storage, bounded metadata, no fallback allocation.
class BoundedHeap {
public:
    static constexpr size_t Capacity = 256u * 1024u;
    static constexpr size_t Alignment = 16;
    static constexpr size_t MaxBlocks = 256;

    void* allocate(size_t bytes) {
        if (!bytes || bytes > Capacity) return nullptr;
        const size_t size = (bytes + Alignment - 1u) & ~(Alignment - 1u);
        size_t slot = MaxBlocks;
        for (size_t i = 0; i < MaxBlocks; ++i)
            if (!blocks_[i].size) { slot = i; break; }
        if (slot == MaxBlocks) return nullptr;
        size_t offset = 0;
        while (offset <= Capacity - size) {
            size_t next = offset;
            for (const auto& block : blocks_) {
                if (block.size && offset < block.offset + block.size &&
                    block.offset < offset + size) {
                    const size_t end = block.offset + block.size;
                    if (end > next) next = end;
                }
            }
            if (next != offset) { offset = next; continue; }
            blocks_[slot] = {offset, size, bytes};
            used_ += size;
            if (used_ > peak_) peak_ = used_;
            wipe(storage_ + offset, size);
            return storage_ + offset;
        }
        return nullptr;
    }

    bool release(void* pointer) {
        if (!pointer) return true;
        Block* block = find(pointer);
        if (!block) return false;
        wipe(storage_ + block->offset, block->size);
        used_ -= block->size;
        *block = {};
        return true;
    }

    void* resize(void* pointer, size_t bytes) {
        if (!pointer) return allocate(bytes);
        Block* block = find(pointer);
        if (!block) return nullptr;
        if (!bytes) { release(pointer); return nullptr; }
        if (bytes <= block->size) {
            const size_t previous = block->requested;
            if (bytes < previous) wipe(storage_ + block->offset + bytes, block->size - bytes);
            else if (bytes > previous) wipe(storage_ + block->offset + previous, bytes - previous);
            block->requested = bytes;
            return pointer;
        }
        void* replacement = allocate(bytes);
        if (!replacement) return nullptr;
        auto* dst = static_cast<uint8_t*>(replacement);
        const auto* src = static_cast<const uint8_t*>(pointer);
        for (size_t i = 0; i < block->requested; ++i) dst[i] = src[i];
        release(pointer);
        return replacement;
    }

    size_t used() const { return used_; }
    size_t peak() const { return peak_; }

private:
    struct Block { size_t offset, size, requested; };
    alignas(Alignment) uint8_t storage_[Capacity]{};
    Block blocks_[MaxBlocks]{};
    size_t used_ = 0, peak_ = 0;

    Block* find(void* pointer) {
        for (auto& block : blocks_)
            if (block.size && pointer == storage_ + block.offset) return &block;
        return nullptr;
    }

    static void wipe(void* pointer, size_t bytes) {
        auto* p = static_cast<volatile uint8_t*>(pointer);
        for (size_t i = 0; i < bytes; ++i) p[i] = 0;
    }
};

}
#endif
