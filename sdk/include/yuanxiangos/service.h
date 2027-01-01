#ifndef YUANXIANGOS_USER_SERVICE_H
#define YUANXIANGOS_USER_SERVICE_H

#include "syscall.h"

#if defined(__x86_64__)
namespace YuanxiangOS::UserABI::Service {

constexpr uint32_t InterfaceVersion = 1;
constexpr uint32_t NameCapacity = 24;
constexpr uint32_t Capacity = 8;
constexpr uint32_t SSH = 1;
constexpr uint32_t HTTP = 6;
constexpr int32_t NotFound = -2;

enum class State : uint32_t {
    Stopped = 0,
    Starting = 1,
    Running = 2,
    Stopping = 3,
    Failed = 4
};

struct Entry {
    uint32_t version;
    uint32_t id;
    char name[NameCapacity];
};

struct Status {
    uint32_t version;
    uint32_t id;
    uint32_t state;
    uint32_t configured;
    uint32_t enabled;
    uint32_t pid;
    uint32_t exit_code;
    uint32_t reserved;
};

static_assert(sizeof(Entry) == 32, "Service enumeration ABI mismatch");
static_assert(sizeof(Status) == 32, "Service status ABI mismatch");

// Returns 1 for an entry, 0 at end, or a negative error.
// Both enumeration and status require ServiceInspect authority.
inline int32_t enumerate(uint32_t index, Entry& output) {
    return invoke(Call::ServiceEnumerate, index,
                  reinterpret_cast<uintptr_t>(&output), sizeof(output));
}

inline int32_t inspect(uint32_t id, Status& output) {
    return invoke(Call::ServiceInspect, id,
                  reinterpret_cast<uintptr_t>(&output), sizeof(output));
}

// Requires ServiceControl authority. Success means request accepted,
// not that the service has reached its final state.
inline int32_t enable(uint32_t id, bool enabled) {
    return invoke(Call::ServiceControl, id, enabled ? 1u : 0u);
}

}
#endif
#endif
