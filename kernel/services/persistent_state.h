#ifndef YUANXIANGOS_PERSISTENT_STATE_H
#define YUANXIANGOS_PERSISTENT_STATE_H

#include "../storage/persistent_files.h"

namespace YuanxiangOS::Services::PersistentState {

namespace F = Storage::PersistentFiles;
using Status = F::Status;

constexpr uint32_t ConfigVersion = 1;
constexpr uint32_t ConfigBytes = 20;
constexpr uint32_t LogCapacity = 2048;
constexpr uint32_t LogBatchBytes = 512;
constexpr uint64_t LogFlushIntervalMs = 30000;
constexpr uint64_t LogMinimumCommitIntervalMs = 5000;

// Non-secret persistence preferences only. No authentication material,
// network credentials, SSH private keys or management capabilities.
struct Configuration {
    bool persist_logs;
    uint32_t log_limit;
};

struct Statistics {
    uint64_t accepted_bytes;
    uint64_t dropped_bytes;
    uint64_t committed_batches;
    uint64_t failed_commits;
    uint32_t buffered_bytes;
    bool bound;
    bool failed;
};

// Stable caller-owned state in trusted serialized kernel context.
// The bound volume must remain alive and exclusively reserved for this service
// until unbind. No allocation, implicit formatting or automatic mounting.
struct State {
    F::Volume* volume;
    Configuration configuration;
    Statistics counters;
    Storage::MediaGeneration generation;
    uint64_t sequence;
    uint64_t last_commit_ms;
    uint64_t pending_since_ms;
    uint32_t pending_length;
    uint32_t history_length;
    bool dirty;
    uint8_t pending[LogCapacity];
    uint8_t history[LogCapacity];
    uint8_t candidate[LogCapacity];
};

constexpr Configuration defaults() { return {false, LogCapacity}; }

bool encode_configuration(const Configuration& config, uint8_t* output, uint32_t capacity);
bool decode_configuration(const uint8_t* input, uint32_t length, Configuration& config);

// Explicit binding reads existing settings and history without writing.
// Missing settings use safe defaults; malformed settings fail closed.
Status bind(State& state, F::Volume& volume, uint64_t now_ms);
void unbind(State& state);
Status update_configuration(State& state, const Configuration& config);
Configuration configuration(const State& state);
Statistics statistics(const State& state);

// Only explicitly approved non-secret text may enter this sink.
// Sanitization controls character encoding, not confidentiality. Never pass
// arbitrary user logs, credentials or private configuration to this sink.
// No disk I/O from enqueue; existing serial logging remains independent.
uint32_t enqueue(State& state, const char* text, uint32_t length, uint64_t now_ms);

// Caller invokes from trusted main context, never from a syscall or IRQ.
// At most one transaction per call, with batching and minimum spacing.
Status poll(State& state, uint64_t now_ms);

} // namespace YuanxiangOS::Services::PersistentState
#endif
