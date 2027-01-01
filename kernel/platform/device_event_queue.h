#ifndef YUANXIANGOS_PLATFORM_DEVICE_EVENT_QUEUE_H
#define YUANXIANGOS_PLATFORM_DEVICE_EVENT_QUEUE_H

#include <stdint.h>

namespace YuanxiangOS::Platform {

enum class DeviceEventKind : uint8_t {
    Discovered,
    Missing,
    IdentityChanged
};

struct DeviceEvent {
    uint32_t device_id;
    DeviceEventKind kind;
    uint64_t sequence;
};

// Single BSP main-context queue. No callbacks, allocation or IRQ operations.
// Overflow is latched until the consumer explicitly acknowledges a complete
// inventory reconciliation. Events are hints, never DMA release authority.
class DeviceEventQueue {
public:
    static constexpr uint32_t Capacity = 256;

    bool push(uint32_t id, DeviceEventKind kind) {
        if (!id) return false;
        if (kind != DeviceEventKind::Discovered && kind != DeviceEventKind::Missing &&
            kind != DeviceEventKind::IdentityChanged) return false;
        if (sequence_ == UINT64_MAX) {
            overflow_ = true;
            return false;
        }
        const uint64_t sequence = ++sequence_;
        if (count_ == Capacity) {
            overflow_ = true;
            return false;
        }
        entries_[tail_] = {id, kind, sequence};
        tail_ = (tail_ + 1) % Capacity;
        ++count_;
        return true;
    }

    bool pop(DeviceEvent& event) {
        if (!count_) return false;
        event = entries_[head_];
        head_ = (head_ + 1) % Capacity;
        --count_;
        return true;
    }

    uint32_t count() const { return count_; }
    bool overflowed() const { return overflow_; }
    uint64_t sequence() const { return sequence_; }

    // The consumer must reconcile all registry records before calling this.
    // An intervening event invalidates that reconciliation snapshot.
    bool acknowledge_reconciliation(uint64_t observed_sequence) {
        if (count_ || observed_sequence != sequence_ || sequence_ == UINT64_MAX) return false;
        overflow_ = false;
        return true;
    }

private:
    DeviceEvent entries_[Capacity]{};
    uint32_t head_ = 0;
    uint32_t tail_ = 0;
    uint32_t count_ = 0;
    uint64_t sequence_ = 0;
    bool overflow_ = false;
};

}
#endif
