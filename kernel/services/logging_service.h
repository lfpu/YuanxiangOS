#ifndef YUANXIANGOS_LOGGING_SERVICE_H
#define YUANXIANGOS_LOGGING_SERVICE_H

#include "service_registry.h"
#include "logging_policy.h"
#include "persistent_state.h"
#include "log_buffer.h"

namespace YuanxiangOS::Services::Logging {

// Input must already have passed kernel user-memory validation.
uint32_t write_user(const char* data, uint32_t bytes);
Statistics statistics();

// Trusted structured events only; never pass arbitrary user payloads.
void record(L::Level level, L::Source source, L::Event event,
            uint32_t subject = 0, int32_t result = 0, uint32_t detail = 0);
bool query(const L::Request& request, L::Page& page);
void poll();

// Optional persistent sink. Trusted serialized main context only.
// The caller retains ownership of the volume and must unbind before closing.
PersistentState::Status bind_persistence(PersistentState::F::Volume& volume, uint64_t now_ms);
void unbind_persistence();
PersistentState::Status configure_persistence(const PersistentState::Configuration& config);
PersistentState::Statistics persistence_statistics();

// Fixed, non-secret kernel events only. Arbitrary user log submissions are
// deliberately excluded from persistent storage.
enum class PersistentEvent : uint8_t {
    RuntimeReady,
    StorageAttached,
    NetworkReady,
    NetworkUnavailable
};
uint32_t record_event(PersistentEvent event, uint64_t now_ms);
PersistentState::Status poll_persistence(uint64_t now_ms);
ServiceStatus status();
bool request_enabled(bool enabled);

}
#endif
