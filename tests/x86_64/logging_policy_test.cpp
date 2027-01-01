#include "../../kernel/services/logging_policy.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::Services::Logging;

struct Sink {
    uint8_t output[32]{};
    uint32_t count = 0;
    uint32_t limit = 32;
    uint32_t attempts = 0;
    bool put(uint8_t value) {
        ++attempts;
        if (count >= limit) return false;
        output[count++] = value;
        return true;
    }
};

int main() {
    Statistics stats{};
    Sink sink;
    const char input[] = {'A', '\n', '\r', '\t', '\0', '\x1b', '\x7f', static_cast<char>(0xff), 'Z'};
    assert(write(stats, sink, nullptr, 9) == 0);
    assert(write(stats, sink, input, 0) == 0);
    assert(stats.requests == 0 && sink.attempts == 0);
    assert(write(stats, sink, input, sizeof(input)) == sizeof(input));
    assert(std::memcmp(sink.output, "A???????Z", sizeof(input)) == 0);
    assert(stats.requests == 1 && stats.accepted_bytes == 9);
    assert(stats.written_bytes == 9 && stats.dropped_bytes == 0);
    assert(stats.sanitized_bytes == 7 && stats.sink_timeouts == 0);

    Sink partial;
    partial.limit = 2;
    assert(write(stats, partial, input, sizeof(input)) == 2);
    assert(partial.attempts == 3 && partial.count == 2);
    assert(stats.requests == 2 && stats.accepted_bytes == 18);
    assert(stats.written_bytes == 11 && stats.dropped_bytes == 7);
    assert(stats.sanitized_bytes == 8 && stats.sink_timeouts == 1);

    Sink unavailable;
    unavailable.limit = 0;
    assert(write(stats, unavailable, input, sizeof(input)) == 0);
    assert(unavailable.attempts == 1);
    assert(stats.written_bytes == 11 && stats.dropped_bytes == 16);
    assert(stats.sink_timeouts == 2);

    Sink recovered;
    assert(write(stats, recovered, "OK", 2) == 2);
    assert(stats.written_bytes == 13 && stats.dropped_bytes == 16);
    assert(stats.accepted_bytes == stats.written_bytes + stats.dropped_bytes);
    uint64_t counter = UINT64_MAX - 1;
    accumulate(counter, 10);
    assert(counter == UINT64_MAX);
    accumulate(counter, 1);
    assert(counter == UINT64_MAX);
    for (unsigned i = 0; i < 256; ++i) {
        const uint8_t expected = i >= 32 && i < 127 ? static_cast<uint8_t>(i) : static_cast<uint8_t>('?');
        assert(sanitize(static_cast<uint8_t>(i)) == expected);
    }
    std::puts("PASS: logging sanitization, invalid input, partial writes, sink timeout, recovery and saturated accounting");
}
