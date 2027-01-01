#ifndef YUANXIANGOS_VIRTIO_SPLIT_QUEUE_H
#define YUANXIANGOS_VIRTIO_SPLIT_QUEUE_H

#include <stdint.h>
#include "virtio_pci.h"
#include "../../platform/dma.h"

namespace YuanxiangOS::Virtio {

constexpr uint16_t SplitQueueCapacity = 64;
constexpr uint16_t DescriptorNext = 1;
constexpr uint16_t DescriptorWrite = 2;
constexpr uint16_t QueueNoInterrupt = 1;

struct SplitDescriptor {
    uint64_t address;
    uint32_t length;
    uint16_t flags;
    uint16_t next;
};
struct SplitAvailableRing {
    uint16_t flags;
    uint16_t index;
    uint16_t ring[SplitQueueCapacity];
};
struct SplitUsedElement {
    uint32_t id;
    uint32_t length;
};
struct SplitUsedRing {
    uint16_t flags;
    uint16_t index;
    SplitUsedElement ring[SplitQueueCapacity];
};
static_assert(sizeof(SplitDescriptor) == 16, "VirtIO descriptor layout");
static_assert(sizeof(SplitUsedElement) == 8, "VirtIO used element layout");
static_assert(__builtin_offsetof(SplitAvailableRing, ring) == 4, "Available ring layout");
static_assert(__builtin_offsetof(SplitUsedRing, ring) == 4, "Used ring layout");
static_assert(sizeof(SplitDescriptor) * SplitQueueCapacity <= Memory::PageSize, "Descriptor table capacity");
static_assert(sizeof(SplitAvailableRing) <= Memory::PageSize, "Available ring capacity");
static_assert(sizeof(SplitUsedRing) <= Memory::PageSize, "Used ring capacity");

// Split-ring storage and polling transport for modern VirtIO devices.
// First implementation supports one in-flight descriptor chain per queue.
// No packed ring, indirect descriptors or EVENT_IDX.
// Completion notifications are disabled by default. An interrupt-aware
// driver may explicitly enable them and own the shared ISR acknowledgement.
class SplitQueue {
public:
    SplitQueue() = default;
    SplitQueue(const SplitQueue&) = delete;
    SplitQueue& operator=(const SplitQueue&) = delete;

    bool configure(VirtioPCITransport& transport, uint16_t queue_index, uint16_t minimum_size = 2) {
        if (storage_.ready() || !transport.common || !minimum_size || minimum_size > SplitQueueCapacity) return false;
        auto* c = transport.common;
        if (queue_index >= c->num_queues || !(c->device_status & 8u) || (c->device_status & 4u)) return false;
        c->queue_select = queue_index;
        if (c->queue_enable) return false;
        uint16_t maximum = c->queue_size;
        if (maximum > SplitQueueCapacity) maximum = SplitQueueCapacity;
        if (maximum < minimum_size) return false;
        uint16_t chosen = 1;
        while (uint32_t(chosen) * 2u <= maximum) chosen *= 2;
        if (chosen < minimum_size) return false;
        const uint16_t notify_offset = c->queue_notify_off;
        const uint64_t displacement = uint64_t(notify_offset) * transport.notify_multiplier;
        if (!transport.notify_base || displacement + 2u > transport.notify_length ||
            ((transport.notify_base + static_cast<uintptr_t>(displacement)) & 1u)) return false;
        if (!storage_.allocate(3u * Memory::PageSize)) return false;
        const uintptr_t cpu = storage_.cpu_address();
        const uint64_t dma = storage_.device_address();
        descriptors_ = reinterpret_cast<volatile SplitDescriptor*>(cpu);
        available_ = reinterpret_cast<volatile SplitAvailableRing*>(cpu + Memory::PageSize);
        used_ = reinterpret_cast<volatile SplitUsedRing*>(cpu + 2u * Memory::PageSize);
        size_ = chosen;
        index_ = queue_index;
        notify_offset_ = notify_offset;
        last_used_ = 0;
        next_available_ = 0;
        available_->flags = QueueNoInterrupt;
        if (!storage_.publish()) return false;
        c->queue_size = size_;
        c->queue_msix_vector = 0xffffu;
        c->queue_desc = dma;
        c->queue_driver = dma + Memory::PageSize;
        c->queue_device = dma + 2u * Memory::PageSize;
        Platform::DmaBuffer::barrier();
        c->queue_enable = 1;
        configured_ = c->queue_enable == 1;
        return configured_;
    }

    bool ready() const { return configured_ && !failed_; }
    bool allocated() const { return storage_.ready(); }
    uint16_t size() const { return size_; }
    bool pending() const { return pending_; }

    // Available ring flags are driver-owned. EVENT_IDX is not negotiated.
    // Serialize control changes against the owning device IRQ callback.
    bool set_completion_interrupts(bool enabled) {
        if (!ready() || !available_) return false;
        available_->flags = enabled ? 0u : QueueNoInterrupt;
        Platform::DmaBuffer::barrier();
        return true;
    }

    // Non-consuming completion observation. The caller must still use
    // poll() to validate the used ID, length and exact index advance.
    bool completion_pending() const {
        if (!ready() || !pending_ || !used_) return false;
        Platform::DmaBuffer::barrier();
        return used_->index != last_used_;
    }

    // Configure a bounded descriptor belonging to the single pending chain.
    // Buffer ownership and publication remain the device driver's duty.
    bool descriptor(uint16_t slot, const Platform::DmaBuffer& buffer, uint32_t offset,
                    uint32_t length, bool device_writes, bool has_next, uint16_t next = 0) {
        if (!ready() || pending_ || slot >= size_ || !buffer.published() || buffer.quarantined() ||
            !buffer.contains(offset, length) || (has_next && (next >= size_ || next == slot))) return false;
        descriptors_[slot].address = buffer.device_address() + offset;
        descriptors_[slot].length = length;
        descriptors_[slot].flags = (device_writes ? DescriptorWrite : 0u) | (has_next ? DescriptorNext : 0u);
        descriptors_[slot].next = has_next ? next : 0;
        descriptor_valid_[slot] = true;
        return true;
    }

    bool submit(VirtioPCITransport& transport, uint16_t head) {
        if (!ready() || pending_ || head >= size_ || !transport.common ||
            !(transport.common->device_status & 4u)) return false;
        // Reject uninitialized descriptors, cycles and invalid chain links.
        uint64_t visited = 0;
        uint16_t slot = head;
        uint64_t writable_bytes = 0;
        for (;;) {
            if (slot >= size_ || !descriptor_valid_[slot] || (visited & (1ULL << slot))) return false;
            visited |= 1ULL << slot;
            const uint16_t flags = descriptors_[slot].flags;
            if (flags & ~(DescriptorNext | DescriptorWrite)) return false;
            if (flags & DescriptorWrite) writable_bytes += descriptors_[slot].length;
            if (!(flags & DescriptorNext)) break;
            slot = descriptors_[slot].next;
        }
        expected_head_ = head;
        writable_bytes_ = writable_bytes;
        pending_ = true;
        available_->ring[next_available_ % size_] = head;
        Platform::DmaBuffer::barrier();
        ++next_available_;
        available_->index = next_available_;
        Platform::DmaBuffer::barrier();
        if (!VirtioPCI::notify(transport, index_, notify_offset_)) {
            failed_ = true;
            return false;
        }
        return true;
    }

    enum class Completion { Waiting, Complete, Invalid };
    // Polling clients retain the original ISR acknowledgement behavior.
    // IRQ-aware clients must pass false for both RX and TX queues because
    // ISR Status is shared and reading it clears pending device causes.
    Completion poll(VirtioPCITransport& transport, uint32_t& used_bytes,
                    bool acknowledge_isr = true) {
        used_bytes = 0;
        if (!ready() || !pending_) return Completion::Invalid;
        const uint16_t observed = used_->index;
        if (observed == last_used_) return Completion::Waiting;
        Platform::DmaBuffer::barrier();
        if (uint16_t(observed - last_used_) != 1u) {
            failed_ = true;
            return Completion::Invalid;
        }
        const uint16_t slot = last_used_ % size_;
        const uint32_t id = used_->ring[slot].id;
        const uint32_t length = used_->ring[slot].length;
        if (id != expected_head_ || uint64_t(length) > writable_bytes_) {
            failed_ = true;
            return Completion::Invalid;
        }
        ++last_used_;
        pending_ = false;
        for (uint16_t i = 0; i < size_; ++i) descriptor_valid_[i] = false;
        if (acknowledge_isr && transport.isr) (void)*transport.isr;
        used_bytes = length;
        return Completion::Complete;
    }

    bool release_after_reset(bool confirmed) {
        if (!storage_.release_after_quiesce(confirmed)) {
            failed_ = true;
            return false;
        }
        descriptors_ = nullptr;
        available_ = nullptr;
        used_ = nullptr;
        size_ = index_ = notify_offset_ = last_used_ = next_available_ = expected_head_ = 0;
        writable_bytes_ = 0;
        configured_ = pending_ = failed_ = false;
        for (uint16_t i = 0; i < SplitQueueCapacity; ++i) descriptor_valid_[i] = false;
        return true;
    }

private:
    Platform::DmaBuffer storage_;
    volatile SplitDescriptor* descriptors_ = nullptr;
    volatile SplitAvailableRing* available_ = nullptr;
    volatile SplitUsedRing* used_ = nullptr;
    uint16_t size_ = 0, index_ = 0, notify_offset_ = 0;
    uint16_t last_used_ = 0, next_available_ = 0, expected_head_ = 0;
    uint64_t writable_bytes_ = 0;
    bool descriptor_valid_[SplitQueueCapacity]{};
    bool configured_ = false, pending_ = false, failed_ = false;
};

}
#endif
