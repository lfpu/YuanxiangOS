#if !defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#error Fixture time adapter cannot be compiled for production
#endif

#include <yuanxiangos/web_management.h>
#include <stdint.h>

extern "C" bool yuanxiangos_web_fixture_time(uint64_t* epoch, uint64_t* monotonic_ms) {
    if (!epoch || !monotonic_ms) return false;
    *epoch = 0;
    *monotonic_ms = 0;
    YuanxiangOS::UserABI::WebManagement::TimeObservation observation{};
    if (YuanxiangOS::UserABI::WebManagement::observe_time(observation) != 0 ||
        observation.fixture != 1 || observation.reserved || !observation.epoch ||
        observation.epoch > 253402300799ULL) return false;
    *epoch = observation.epoch;
    *monotonic_ms = observation.monotonic_ms;
    return true;
}
