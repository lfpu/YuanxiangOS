#ifndef YUANXIANGOS_TLS_DEADLINE_H
#define YUANXIANGOS_TLS_DEADLINE_H

#include <stdint.h>

namespace YuanxiangOS::Web::TLS {

// Absolute operation budget on the wrapping 32-bit YuanxiangOS tick clock.
// A retry never extends the original budget.
class Deadline {
public:
    static constexpr uint32_t MaxTicks = 60000;

    Deadline(uint32_t start, uint32_t duration)
        : start_(start), duration_(duration <= MaxTicks ? duration : 0) {}

    uint32_t remaining(uint32_t now) const {
        if (!duration_) return 0;
        const uint32_t elapsed = now - start_;
        return elapsed < duration_ ? duration_ - elapsed : 0;
    }

    bool expired(uint32_t now) const { return remaining(now) == 0; }

private:
    uint32_t start_;
    uint32_t duration_;
};

}
#endif
