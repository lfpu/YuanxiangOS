#ifndef YUANXIANGOS_VIRTIO_SPLIT_QUEUE_TEST_H
#define YUANXIANGOS_VIRTIO_SPLIT_QUEUE_TEST_H

#include "split_queue.h"

namespace YuanxiangOS::Virtio {

// Simulate a device using ordinary kernel memory. No PCI hardware is
// enabled, no real device receives DMA addresses, and all pages are reclaimed.
inline bool split_queue_self_test() {
    const auto before = Memory::PhysicalMemory::stats();
    VirtioCommonConfig common{};
    alignas(2) volatile uint16_t notification = 0xffffu;
    volatile uint8_t isr = 0;
    VirtioPCITransport transport{};
    transport.common = &common;
    transport.notify_base = reinterpret_cast<uintptr_t>(&notification);
    transport.notify_length = sizeof(notification);
    transport.notify_multiplier = 2;
    transport.isr = &isr;
    common.num_queues = 2;
    common.queue_size = 64;
    common.device_status = 11;
    SplitQueue queue;
    Platform::DmaBuffer buffer;
    bool ok = !queue.configure(transport, 2);
    ok = ok && !queue.configure(transport, 0, 65);
    if (!queue.configure(transport, 0)) {
        queue.release_after_reset(true);
        return false;
    }
    if (!buffer.allocate(4096)) {
        queue.release_after_reset(true);
        return false;
    }
    ok = ok && queue.ready() && queue.size() == 64;
    ok = ok && common.queue_enable == 1;
    ok = ok && common.queue_driver == common.queue_desc + Memory::PageSize;
    ok = ok && common.queue_device == common.queue_desc + 2u * Memory::PageSize;
    ok = ok && !queue.descriptor(0, buffer, 0, 32, false, false);
    ok = ok && buffer.publish();
    ok = ok && !queue.descriptor(64, buffer, 0, 32, false, false);
    ok = ok && !queue.descriptor(0, buffer, 4090, 32, false, false);
    ok = ok && !queue.descriptor(0, buffer, 0, 32, false, true, 0);
    ok = ok && !queue.submit(transport, 0);
    common.device_status = 15;
    // Construct a cycle and ensure it is rejected before ring publication.
    ok = ok && queue.descriptor(0, buffer, 0, 32, false, true, 1);
    ok = ok && queue.descriptor(1, buffer, 64, 32, true, true, 0);
    ok = ok && !queue.submit(transport, 0);
    ok = ok && !queue.pending();
    auto* available = reinterpret_cast<volatile SplitAvailableRing*>(static_cast<uintptr_t>(common.queue_driver));
    auto* used = reinterpret_cast<volatile SplitUsedRing*>(static_cast<uintptr_t>(common.queue_device));
    ok = ok && available->index == 0;
    ok = ok && available->flags == QueueNoInterrupt;
    ok = ok && !queue.completion_pending();
    ok = ok && queue.set_completion_interrupts(true);
    ok = ok && available->flags == 0;
    ok = ok && queue.set_completion_interrupts(false);
    ok = ok && available->flags == QueueNoInterrupt;
    // Exercise successful requests, including ring slot wraparound.
    for (uint32_t i = 0; ok && i < 130; ++i) {
        ok = queue.descriptor(0, buffer, 0, 32, false, true, 1) &&
             queue.descriptor(1, buffer, 64, 32, true, false) &&
             queue.submit(transport, 0);
        if (!ok) break;
        ok = queue.pending() && notification == 0 && available->index == uint16_t(i + 1) &&
             available->ring[i % queue.size()] == 0;
        uint32_t length = 0;
        ok = ok && !queue.completion_pending();
        ok = ok && queue.poll(transport, length) == SplitQueue::Completion::Waiting;
        ok = ok && !queue.submit(transport, 0);
        ok = ok && !queue.descriptor(0, buffer, 0, 32, false, false);
        used->ring[i % queue.size()].id = 0;
        used->ring[i % queue.size()].length = 32;
        Platform::DmaBuffer::barrier();
        used->index = uint16_t(i + 1);
        ok = ok && queue.completion_pending();
        // Repeated observation must not consume a completed request.
        ok = ok && queue.completion_pending();
        ok = ok && queue.poll(transport, length, false) == SplitQueue::Completion::Complete;
        ok = ok && length == 32 && !queue.pending() && !queue.completion_pending();
    }
    // Never accept a device completion that exceeds writable descriptor bytes.
    if (ok) {
        ok = queue.descriptor(0, buffer, 0, 32, true, false) && queue.submit(transport, 0);
        if (ok) {
            used->ring[130 % queue.size()].id = 0;
            used->ring[130 % queue.size()].length = 33;
            Platform::DmaBuffer::barrier();
            used->index = 131;
            uint32_t length = 0;
            ok = queue.poll(transport, length) == SplitQueue::Completion::Invalid && !queue.ready();
        }
    }
    // The simulated device is stopped synchronously; real drivers must
    // wait for actual hardware reset acknowledgement before reclamation.
    common.device_status = 0;
    common.queue_enable = 0;
    const bool queue_released = queue.release_after_reset(true);
    const bool buffer_released = buffer.release_after_quiesce(true);
    ok = ok && !queue.set_completion_interrupts(true) && !queue.completion_pending();
    const auto after = Memory::PhysicalMemory::stats();
    return ok && queue_released && buffer_released && !queue.allocated() && !buffer.ready() &&
           before.free_pages == after.free_pages && before.reserved_pages == after.reserved_pages &&
           before.allocated_pages == after.allocated_pages;
}

}
#endif
