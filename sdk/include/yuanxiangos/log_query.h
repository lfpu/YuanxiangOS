#ifndef YUANXIANGOS_LOG_QUERY_H
#define YUANXIANGOS_LOG_QUERY_H

#include <stdint.h>
#include "syscall.h"

namespace YuanxiangOS::UserABI::Log {

constexpr uint32_t InterfaceVersion = 1;
constexpr uint32_t Capacity = 256;
constexpr uint32_t PageCapacity = 8;

enum class Level : uint32_t {
    Debug = 1, Info = 2, Warning = 3, Error = 4
};

enum class Source : uint32_t {
    Runtime = 1, Network = 2, Storage = 3, SSH = 4,
    HTTP = 5, Logging = 6, Identity = 7, Watchdog = 8,
    Application = 9, Audit = 10
};

// Only supervisor-defined events are retained. No arbitrary strings,
// pointers, credentials, session tokens or user-supplied log payloads.
enum class Event : uint32_t {
    RuntimeReady = 1,
    StorageAttached = 2,
    NetworkReady = 3,
    NetworkUnavailable = 4,
    ServiceStateChanged = 5,
    ServiceRequest = 6,
    ApplicationStarted = 7,
    ApplicationStopped = 8,
    AuthorizationGranted = 9,
    AuthorizationRejected = 10,
    SerialSinkFailed = 11,
    SerialSinkRecovered = 12,
    PersistenceFailed = 13,
    ServiceRegistryReady = 14
};

struct Record {
    uint64_t sequence;
    uint64_t monotonic_ms;
    uint32_t level;
    uint32_t source;
    uint32_t event;
    uint32_t subject;
    int32_t result;
    uint32_t detail;
};

struct Request {
    uint32_t version;
    uint32_t limit;
    uint64_t after_sequence;
    uint32_t source;
    uint32_t level;
};

struct Page {
    uint32_t version;
    uint32_t count;
    uint64_t oldest_sequence;
    uint64_t newest_sequence;
    uint64_t next_sequence;
    uint64_t overwritten;
    uint32_t gap;
    uint32_t more;
    Record records[PageCapacity];
};

static_assert(sizeof(Record) == 40, "Log record wire ABI");
static_assert(sizeof(Request) == 24, "Log request wire ABI");
static_assert(sizeof(Page) == 368, "Log page wire ABI");

constexpr bool valid_level(uint32_t value) {
    return value >= 1 && value <= static_cast<uint32_t>(Level::Error);
}
constexpr bool valid_source(uint32_t value) {
    return value >= 1 && value <= static_cast<uint32_t>(Source::Audit);
}
constexpr bool valid_request(const Request& request) {
    return request.version == InterfaceVersion && request.limit > 0 &&
           request.limit <= PageCapacity &&
           (!request.source || valid_source(request.source)) &&
           (!request.level || valid_level(request.level));
}

#if defined(__x86_64__)
inline int32_t query(const Request& request, Page& page) {
    return invoke(Call::LogQuery, reinterpret_cast<uintptr_t>(&request),
                  sizeof(Request), reinterpret_cast<uintptr_t>(&page), sizeof(Page));
}
#endif

} // namespace YuanxiangOS::UserABI::Log
#endif
