#if !defined(GRAPHOS_WEB_MANAGEMENT_FIXTURE)
#error Fixture time adapter cannot be compiled for production
#endif

#include <graphos/web_management.h>
#include <stdint.h>

extern "C" bool graphos_web_fixture_time(uint64_t* epoch, uint64_t* monotonic_ms) {
    if (!epoch || !monotonic_ms) return false;
    *epoch = 0;
    *monotonic_ms = 0;
    GraphOS::UserABI::WebManagement::TimeObservation observation{};
    if (GraphOS::UserABI::WebManagement::observe_time(observation) != 0 ||
        observation.fixture != 1 || observation.reserved || !observation.epoch ||
        observation.epoch > 253402300799ULL) return false;
    *epoch = observation.epoch;
    *monotonic_ms = observation.monotonic_ms;
    return true;
}
