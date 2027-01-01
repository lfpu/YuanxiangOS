#ifndef YUANXIANGOS_RUNTIME_IDLE_ACCOUNTING_H
#define YUANXIANGOS_RUNTIME_IDLE_ACCOUNTING_H

#include <stdint.h>

namespace YuanxiangOS::Runtime {

// BSP-owned accounting. The caller serializes entry and exit with IRQ delivery.
// This measures elapsed time around HLT, not hardware C-state residency or power.
class IdleAccounting {
public:
    struct Snapshot {
        uint64_t entries=0;
        uint64_t returns=0;
        uint64_t elapsed_ns=0;
        uint64_t idle_ns=0;
        uint64_t maximum_idle_ns=0;
        uint64_t invalid_samples=0;
        uint64_t deferred_entries=0;
        bool active=false;
    };

    void reset(uint64_t now) noexcept {
        data_={};
        origin_=now;
        previous_=now;
        start_=now;
    }

    bool enter(uint64_t now) noexcept {
        if (data_.active || !valid(now)) {
            increment(data_.invalid_samples);
            return false;
        }
        previous_=now;
        start_=now;
        data_.active=true;
        increment(data_.entries);
        return true;
    }

    bool leave(uint64_t now) noexcept {
        if (!data_.active) {
            increment(data_.invalid_samples);
            return false;
        }
        data_.active=false;
        increment(data_.returns);
        if (!valid(now)) {
            increment(data_.invalid_samples);
            return false;
        }
        previous_=now;
        const uint64_t duration=now-start_;
        data_.idle_ns=add(data_.idle_ns,duration);
        if (duration>data_.maximum_idle_ns) data_.maximum_idle_ns=duration;
        return true;
    }

    void defer() noexcept { increment(data_.deferred_entries); }

    Snapshot snapshot(uint64_t now) const noexcept {
        Snapshot result=data_;
        result.elapsed_ns=(valid(now) ? now : previous_)-origin_;
        return result;
    }

private:
    static uint64_t add(uint64_t a,uint64_t b) noexcept {
        return b>UINT64_MAX-a ? UINT64_MAX : a+b;
    }
    static void increment(uint64_t& value) noexcept { value=add(value,1); }
    bool valid(uint64_t now) const noexcept {
        return now!=UINT64_MAX && now>=previous_;
    }
    Snapshot data_{};
    uint64_t origin_=0;
    uint64_t previous_=0;
    uint64_t start_=0;
};

}
#endif
