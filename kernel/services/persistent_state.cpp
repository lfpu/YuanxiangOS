#include "persistent_state.h"
#include "logging_policy.h"

namespace YuanxiangOS::Services::PersistentState {
namespace {
namespace P = Storage::Persistent;
namespace E = Storage::PartitionEncoding;
constexpr uint8_t Magic[8] = {'G','R','S','T','A','T','E','1'};
constexpr char ConfigName[] = "service.cfg";
constexpr char LogName[] = "service.log";

bool valid(const Configuration& config) {
    return config.log_limit >= LogBatchBytes && config.log_limit <= LogCapacity;
}

void copy(uint8_t* destination, const uint8_t* source, uint32_t length) {
    for (uint32_t i = 0; i < length; ++i) destination[i] = source[i];
}

void reset(State& state) {
    state.volume = nullptr;
    state.configuration = defaults();
    state.counters = {};
    state.generation = 0;
    state.sequence = 0;
    state.last_commit_ms = 0;
    state.pending_since_ms = 0;
    state.pending_length = 0;
    state.history_length = 0;
    state.dirty = false;
    for (auto& byte : state.pending) byte = 0;
    for (auto& byte : state.history) byte = 0;
    for (auto& byte : state.candidate) byte = 0;
}

Status health(State& state) {
    if (!state.volume || !state.counters.bound) return Status::Unsupported;
    if (state.counters.failed) return Status::RecoveryRequired;
    if (state.volume->store.generation != state.generation ||
        state.volume->store.sequence != state.sequence) {
        state.counters.failed = true;
        return Status::RecoveryRequired;
    }
    F::Capacity capacity{};
    const auto status = F::inspect_capacity(*state.volume, capacity);
    if (status != Status::Ok) state.counters.failed = true;
    return status;
}

Status record_failure(State& state, Status status) {
    Logging::accumulate(state.counters.failed_commits, 1);
    // Never retry an uncertain transaction automatically. Explicit rebinding
    // is required to establish which complete snapshot reached storage.
    state.counters.failed = true;
    return status;
}

bool elapsed(uint64_t now, uint64_t then, uint64_t interval) {
    return now >= then && now - then >= interval;
}
}

bool encode_configuration(const Configuration& config, uint8_t* output, uint32_t capacity) {
    if (!output || capacity < ConfigBytes || !valid(config)) return false;
    copy(output, Magic, sizeof(Magic));
    P::put32(output + 8, ConfigVersion);
    P::put32(output + 12, config.persist_logs ? 1u : 0u);
    P::put32(output + 16, config.log_limit);
    return true;
}

bool decode_configuration(const uint8_t* input, uint32_t length, Configuration& config) {
    config = defaults();
    if (!input || length != ConfigBytes || !E::equal(input, Magic, sizeof(Magic)) ||
        E::le32(input + 8) != ConfigVersion) return false;
    const uint32_t flags = E::le32(input + 12);
    if (flags > 1) return false;
    const Configuration candidate{flags == 1, E::le32(input + 16)};
    if (!valid(candidate)) return false;
    config = candidate;
    return true;
}

Status bind(State& state, F::Volume& volume, uint64_t now_ms) {
    if (state.volume) return Status::Busy;
    reset(state);
    F::Capacity capacity{};
    auto status = F::inspect_capacity(volume, capacity);
    if (status != Status::Ok) return status;
    uint8_t encoded[ConfigBytes]{};
    F::FileInfo info{};
    status = F::stat(volume, ConfigName, info);
    if (status == Status::Ok) {
        if (info.length != ConfigBytes) return Status::Corrupt;
        uint32_t transferred = 0;
        status = F::read(volume, ConfigName, 0, encoded, sizeof(encoded), transferred);
        if (status != Status::Ok) return status;
        if (!decode_configuration(encoded, transferred, state.configuration))
            return Status::Corrupt;
    } else if (status != Status::NotFound) return status;

    status = F::stat(volume, LogName, info);
    if (status == Status::Ok) {
        if (info.length > LogCapacity) {
            reset(state);
            return Status::Corrupt;
        }
        uint32_t transferred = 0;
        status = F::read(volume, LogName, 0, state.history, LogCapacity, transferred);
        if (status != Status::Ok || transferred != info.length) {
            reset(state);
            return status == Status::Ok ? Status::Corrupt : status;
        }
        for (uint32_t i = 0; i < transferred; ++i) {
            if (Logging::sanitize(state.history[i]) != state.history[i]) {
                reset(state);
                return Status::Corrupt;
            }
        }
        state.history_length = transferred;
    } else if (status != Status::NotFound) {
        reset(state);
        return status;
    }
    state.volume = &volume;
    state.generation = volume.store.generation;
    state.sequence = volume.store.sequence;
    state.last_commit_ms = now_ms;
    state.counters.bound = true;
    state.dirty = state.configuration.persist_logs &&
                  state.history_length > state.configuration.log_limit;
    return Status::Ok;
}

void unbind(State& state) {
    // No implicit commit during detach or error recovery.
    reset(state);
}

Status update_configuration(State& state, const Configuration& config) {
    uint8_t encoded[ConfigBytes]{};
    if (!encode_configuration(config, encoded, sizeof(encoded)))
        return Status::InvalidArgument;
    const auto checked = health(state);
    if (checked != Status::Ok) return checked;
    if (state.volume->store.read_only) return Status::ReadOnly;
    const auto status = F::replace(*state.volume, ConfigName, encoded, sizeof(encoded));
    if (status != Status::Ok) {
        if (state.volume->failed) return record_failure(state, status);
        return status;
    }
    state.sequence = state.volume->store.sequence;
    state.configuration = config;
    if (!config.persist_logs) {
        Logging::accumulate(state.counters.dropped_bytes, state.pending_length);
        state.pending_length = 0;
        state.counters.buffered_bytes = 0;
        state.pending_since_ms = 0;
        state.dirty = false;
        for (auto& byte : state.pending) byte = 0;
    } else if (state.history_length > config.log_limit) {
        state.dirty = true;
    }
    return Status::Ok;
}

Configuration configuration(const State& state) {
    if (!state.counters.bound || state.counters.failed) return defaults();
    return state.configuration;
}

Statistics statistics(const State& state) {
    return state.counters;
}

uint32_t enqueue(State& state, const char* text, uint32_t length, uint64_t now_ms) {
    if (!text || !length || !state.counters.bound || state.counters.failed ||
        !state.configuration.persist_logs || !state.volume || state.volume->store.read_only)
        return 0;
    const uint32_t available = LogCapacity - state.pending_length;
    const uint32_t accepted = length < available ? length : available;
    if (accepted && !state.pending_length) state.pending_since_ms = now_ms;
    for (uint32_t i = 0; i < accepted; ++i)
        state.pending[state.pending_length + i] = Logging::sanitize(static_cast<uint8_t>(text[i]));
    state.pending_length += accepted;
    state.counters.buffered_bytes = state.pending_length;
    Logging::accumulate(state.counters.accepted_bytes, accepted);
    Logging::accumulate(state.counters.dropped_bytes, length - accepted);
    return accepted;
}

Status poll(State& state, uint64_t now_ms) {
    if (!state.counters.bound) return Status::Ok;
    const auto checked = health(state);
    if (checked != Status::Ok) return checked;
    if (!state.configuration.persist_logs || state.volume->store.read_only) return Status::Ok;
    if (!state.pending_length && !state.dirty) return Status::Ok;
    if (!elapsed(now_ms, state.last_commit_ms, LogMinimumCommitIntervalMs)) return Status::Ok;
    if (!state.dirty && state.pending_length < LogBatchBytes &&
        !elapsed(now_ms, state.pending_since_ms, LogFlushIntervalMs)) return Status::Ok;

    // Keep the newest bounded byte history. Build it separately so failed
    // commits cannot publish an unconfirmed in-memory history.
    const uint32_t combined = state.history_length + state.pending_length;
    const uint32_t limit = state.configuration.log_limit;
    const uint32_t retained = combined < limit ? combined : limit;
    const uint32_t skip = combined - retained;
    for (uint32_t i = 0; i < retained; ++i) {
        const uint32_t index = skip + i;
        state.candidate[i] = index < state.history_length ? state.history[index] :
                             state.pending[index - state.history_length];
    }
    const auto status = F::replace(*state.volume, LogName, state.candidate, retained);
    if (status != Status::Ok) return record_failure(state, status);
    state.sequence = state.volume->store.sequence;
    copy(state.history, state.candidate, retained);
    for (uint32_t i = retained; i < LogCapacity; ++i) state.history[i] = 0;
    for (auto& byte : state.pending) byte = 0;
    for (auto& byte : state.candidate) byte = 0;
    state.history_length = retained;
    state.pending_length = 0;
    state.pending_since_ms = 0;
    state.last_commit_ms = now_ms;
    state.dirty = false;
    state.counters.buffered_bytes = 0;
    Logging::accumulate(state.counters.committed_batches, 1);
    return Status::Ok;
}

} // namespace YuanxiangOS::Services::PersistentState
