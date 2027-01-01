#ifndef YUANXIANGOS_WEB_TIME_FIXTURE_H
#define YUANXIANGOS_WEB_TIME_FIXTURE_H

#if !defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#error Web time fixture is forbidden outside isolated acceptance builds
#endif

#include <stdint.h>
#include "../platform/clock.h"
#include "../../sdk/include/yuanxiangos/web_management.h"

namespace YuanxiangOS::Services::WebDeployment {

// Test-only UTC anchor. Never represents production clock trust.
// The launcher supplies the explicitly provisioned fixture epoch before dispatch.
class FixtureClock {
public:
    bool bind(uint32_t pid, uint64_t epoch) {
        if (owner_ || !pid || !epoch || epoch > MaxEpoch || !Platform::Clock::ready()) return false;
        owner_ = pid;
        epoch_ = epoch;
        start_ms_ = Platform::Clock::milliseconds64();
        return true;
    }

    bool observe(uint32_t pid, UserABI::WebManagement::TimeObservation& output) const {
        output = {};
        if (!pid || pid != owner_ || !Platform::Clock::ready()) return false;
        const uint64_t now = Platform::Clock::milliseconds64();
        if (now < start_ms_) return false;
        const uint64_t elapsed = (now - start_ms_) / 1000u;
        if (elapsed > MaxEpoch - epoch_) return false;
        output.monotonic_ms = now;
        output.epoch = epoch_ + elapsed;
        output.fixture = 1;
        return true;
    }

    void release_owner(uint32_t pid) {
        if (pid && pid == owner_) {
            owner_ = 0;
            epoch_ = 0;
            start_ms_ = 0;
        }
    }

private:
    static constexpr uint64_t MaxEpoch = 253402300799ULL;
    uint32_t owner_ = 0;
    uint64_t epoch_ = 0;
    uint64_t start_ms_ = 0;
};

inline FixtureClock fixture_clock{};
}
#endif
