#ifndef YUANXIANGOS_PLATFORM_DMA_H
#define YUANXIANGOS_PLATFORM_DMA_H

#include <stdint.h>
#include "../memory/physical_memory.h"
#include "../memory/virtual_memory.h"

namespace YuanxiangOS::Platform {

// Contiguous, identity-mapped DMA storage for the current x86 platform.
// This is not an IOMMU mapping or a general scatter/gather allocator.
// Allocation and release are restricted to the main kernel context.
class DmaBuffer {
public:
    DmaBuffer() = default;
    DmaBuffer(const DmaBuffer&) = delete;
    DmaBuffer& operator=(const DmaBuffer&) = delete;

    bool allocate(uint32_t bytes, uint32_t alignment_pages = 1) {
        if (address_ || !bytes || !alignment_pages || quarantined_) return false;
        const uint32_t pages = static_cast<uint32_t>((uint64_t(bytes) + Memory::PageSize - 1u) / Memory::PageSize);
        const uintptr_t address = Memory::PhysicalMemory::allocate(pages, alignment_pages);
        if (!address) return false;
        const uint64_t capacity = uint64_t(pages) * Memory::PageSize;
        bool valid = capacity <= 0x100000000ULL;
#if defined(__x86_64__)
        valid = valid && uint64_t(address) < 0x100000000ULL;
#endif
        valid = valid && capacity <= 0x100000000ULL - uint64_t(address);
        const uintptr_t root = Memory::VirtualMemory::kernel_directory();
        if (!root) valid = false;
        for (uint32_t i = 0; valid && i < pages; ++i) {
            const uintptr_t page = address + uintptr_t(i) * Memory::PageSize;
            const auto mapping = Memory::VirtualMemory::translate(root, page);
            valid = mapping.present && mapping.writable && !mapping.user && mapping.physical == page;
        }
        if (!valid) {
            Memory::PhysicalMemory::release(address, pages);
            return false;
        }
        auto* data = reinterpret_cast<volatile uint8_t*>(address);
        for (uint64_t i = 0; i < capacity; ++i) data[i] = 0;
        address_ = address;
        pages_ = pages;
        bytes_ = bytes;
        return true;
    }

    uintptr_t cpu_address() const { return address_; }
    uint64_t device_address() const { return uint64_t(address_); }
    uint32_t size() const { return bytes_; }
    uint32_t pages() const { return pages_; }
    bool ready() const { return address_ != 0; }
    bool quarantined() const { return quarantined_; }
    bool published() const { return published_; }

    bool contains(uint64_t offset, uint64_t bytes) const {
        return ready() && bytes && offset < bytes_ && bytes <= uint64_t(bytes_) - offset;
    }

    // Mark before publishing this buffer's address to hardware.
    bool publish() {
        if (!ready() || quarantined_ || published_) return false;
        barrier();
        published_ = true;
        return true;
    }

    // Only the owning driver can confirm that hardware has stopped using it.
    // An unacknowledged reset must never be followed by buffer recycling.
    void quarantine() { if (ready()) quarantined_ = true; }

    bool release_after_quiesce(bool confirmed) {
        if (quarantined_) return false;
        if (!ready()) return true;
        if (published_ && !confirmed) {
            quarantine();
            return false;
        }
        barrier();
        if (!Memory::PhysicalMemory::release(address_, pages_)) {
            quarantine();
            return false;
        }
        address_ = 0;
        pages_ = bytes_ = 0;
        published_ = false;
        return true;
    }

    static void barrier() {
#if defined(__x86_64__)
        asm volatile("mfence" ::: "memory");
#else
        asm volatile("lock; addl $0, (%%esp)" ::: "memory", "cc");
#endif
    }

private:
    uintptr_t address_ = 0;
    uint32_t pages_ = 0;
    uint32_t bytes_ = 0;
    bool published_ = false;
    bool quarantined_ = false;
};

}
#endif
