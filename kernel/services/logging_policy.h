#ifndef YUANXIANGOS_LOGGING_POLICY_H
#define YUANXIANGOS_LOGGING_POLICY_H

#include <stdint.h>

namespace YuanxiangOS::Services::Logging {

constexpr uint32_t SerialPollLimit = 1000;

constexpr uint8_t sanitize(uint8_t value) {
    return value >= 32u && value < 127u ? value : static_cast<uint8_t>('?');
}

struct Statistics {
    uint64_t requests;
    uint64_t accepted_bytes;
    uint64_t written_bytes;
    uint64_t dropped_bytes;
    uint64_t sanitized_bytes;
    uint64_t sink_timeouts;
};

inline void accumulate(uint64_t& value, uint64_t increment) {
    value = increment > UINT64_MAX - value ? UINT64_MAX : value + increment;
}

// Preserve synchronous partial-write semantics while bounding each byte's
// hardware polling cost. Never retain raw user log contents or pointers.
template<typename Sink>
uint32_t write(Statistics& stats, Sink& sink, const char* data, uint32_t bytes) {
    if (!data || !bytes) return 0;
    accumulate(stats.requests, 1);
    accumulate(stats.accepted_bytes, bytes);
    uint32_t written = 0;
    for (; written < bytes; ++written) {
        const uint8_t original = static_cast<uint8_t>(data[written]);
        const uint8_t clean = sanitize(original);
        if (!sink.put(clean)) {
            accumulate(stats.sink_timeouts, 1);
            break;
        }
        if (clean != original) accumulate(stats.sanitized_bytes, 1);
    }
    accumulate(stats.written_bytes, written);
    accumulate(stats.dropped_bytes, bytes - written);
    return written;
}

}
#endif
