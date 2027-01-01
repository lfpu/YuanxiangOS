#ifndef YUANXIANGOS_WEB_RATE_LIMIT_H
#define YUANXIANGOS_WEB_RATE_LIMIT_H

#include <stdint.h>

namespace YuanxiangOS::Web {

// Single-threaded, bounded authentication admission policy.
// All timestamps must come from a monotonic millisecond clock.
// No eviction of active entries: table exhaustion fails closed.
class LoginRateLimit {
public:
    static constexpr uint32_t Capacity = 32;
    static constexpr uint32_t PeerLimit = 5;
    static constexpr uint32_t GlobalLimit = 20;
    static constexpr uint64_t WindowMs = 60000;

    enum class Result : uint8_t {
        Allowed, PeerLimited, GlobalLimited, CapacityExceeded, InvalidClock
    };

    Result admit(uint32_t peer, uint64_t now) {
        if (clock_failed_) return Result::InvalidClock;
        if (initialized_ && now < last_now_) {
            clock_failed_ = true;
            return Result::InvalidClock;
        }
        if (!initialized_) {
            initialized_ = true;
            global_start_ = now;
        }
        last_now_ = now;
        if (now - global_start_ >= WindowMs) {
            global_start_ = now;
            global_attempts_ = 0;
        }
        if (global_attempts_ >= GlobalLimit) return Result::GlobalLimited;

        Entry* existing = nullptr;
        Entry* available = nullptr;
        for (auto& entry : entries_) {
            if (entry.active && now - entry.start >= WindowMs) entry = {};
            if (entry.active && entry.peer == peer) existing = &entry;
            else if (!entry.active && !available) available = &entry;
        }
        if (!existing) {
            if (!available) return Result::CapacityExceeded;
            *available = {true, peer, now, 0};
            existing = available;
        }
        if (existing->attempts >= PeerLimit) return Result::PeerLimited;
        ++existing->attempts;
        ++global_attempts_;
        return Result::Allowed;
    }

private:
    struct Entry {
        bool active;
        uint32_t peer;
        uint64_t start;
        uint32_t attempts;
    };
    Entry entries_[Capacity]{};
    uint64_t last_now_ = 0;
    uint64_t global_start_ = 0;
    uint32_t global_attempts_ = 0;
    bool initialized_ = false;
    bool clock_failed_ = false;
};

}
#endif
