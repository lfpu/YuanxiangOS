#ifndef YUANXIANGOS_USER_WEB_MANAGEMENT_H
#define YUANXIANGOS_USER_WEB_MANAGEMENT_H

#include "syscall.h"
#include "web_configuration.h"

#if defined(__x86_64__)
namespace YuanxiangOS::UserABI::WebManagement {

// Explicitly labelled clock observation. Fixture timestamps must never
// be interpreted as production UTC authorization.
struct TimeObservation {
    uint64_t monotonic_ms;
    uint64_t epoch;
    uint32_t fixture;
    uint32_t reserved;
};
static_assert(sizeof(TimeObservation) == 24, "Web time observation ABI");

inline int32_t observe_time(TimeObservation& output) {
    output = {};
    const int32_t result = invoke(Call::WebObserveTime,
        reinterpret_cast<uintptr_t>(&output), sizeof(output));
    if (result != 0) output = {};
    return result;
}

// One-shot configuration delivery, authorized by the kernel launcher.
// A normal application or an unprovisioned service cannot acquire secrets.
inline int32_t get_configuration(WebConfiguration::Configuration& output) {
    WebConfiguration::clear(output);
    const int32_t result = invoke(Call::WebGetConfiguration,
        reinterpret_cast<uintptr_t>(&output), sizeof(output));
    if (result != 0) WebConfiguration::clear(output);
    return result;
}

}
#endif
#endif
