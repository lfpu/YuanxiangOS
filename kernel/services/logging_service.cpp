#include "logging_service.h"
#include "../port.h"
#include "../platform/clock_source.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Services::Logging {
namespace {
Statistics counters{};
LogBuffer history;
bool observed = false;
bool healthy = false;
PersistentState::State persistent{};

struct SerialSink {
    bool put(uint8_t value) {
        uint32_t spin = 0;
        while (!(inb(0x3FD) & 0x20u) && spin < SerialPollLimit) ++spin;
        if (!(inb(0x3FD) & 0x20u)) return false;
        outb(0x3F8, value);
        return true;
    }
};
}

uint32_t write_user(const char* data, uint32_t bytes) {
    SerialSink sink;
    const uint32_t written = write(counters, sink, data, bytes);
    if (data && bytes) {
        const bool next_healthy = written == bytes;
        if ((!observed && !next_healthy) || (observed && healthy != next_healthy)) {
            record(next_healthy ? L::Level::Info : L::Level::Error,
                   L::Source::Logging, next_healthy ? L::Event::SerialSinkRecovered :
                   L::Event::SerialSinkFailed);
        }
        observed = true;
        healthy = next_healthy;
    }
    return written;
}

Statistics statistics() { return counters; }

void record(L::Level level, L::Source source, L::Event event,
            uint32_t subject, int32_t result, uint32_t detail) {
    const auto flags = X86::save_and_disable_interrupts();
    history.append(Platform::ClockSource::milliseconds(), level, source,
                   event, subject, result, detail);
    X86::restore_interrupts(flags);
}

bool query(const L::Request& request, L::Page& page) {
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = history.query(request, page);
    X86::restore_interrupts(flags);
    return ok;
}

PersistentState::Status bind_persistence(PersistentState::F::Volume& volume, uint64_t now_ms) {
    return PersistentState::bind(persistent, volume, now_ms);
}

void unbind_persistence() {
    PersistentState::unbind(persistent);
}

PersistentState::Status configure_persistence(const PersistentState::Configuration& config) {
    return PersistentState::update_configuration(persistent, config);
}

PersistentState::Statistics persistence_statistics() {
    return PersistentState::statistics(persistent);
}

uint32_t record_event(PersistentEvent event, uint64_t now_ms) {
    if (!persistent.counters.bound || persistent.counters.failed) return 0;
    const char* text = nullptr;
    switch (event) {
        case PersistentEvent::RuntimeReady: text = "[runtime] ready; "; break;
        case PersistentEvent::StorageAttached: text = "[storage] attached; "; break;
        case PersistentEvent::NetworkReady: text = "[network] ready; "; break;
        case PersistentEvent::NetworkUnavailable: text = "[network] unavailable; "; break;
        default: return 0;
    }
    uint32_t length = 0;
    while (text[length]) ++length;
    return PersistentState::enqueue(persistent, text, length, now_ms);
}

PersistentState::Status poll_persistence(uint64_t now_ms) {
    return PersistentState::poll(persistent, now_ms);
}

void poll() {
    // No additional timer or disk I/O on an unbound default system.
    // Persistence failure never changes the existing serial sink health.
    if (!persistent.counters.bound || persistent.counters.failed) return;
    poll_persistence(Platform::ClockSource::milliseconds());
}

ServiceStatus status() {
    if (!observed) return {ServiceState::Starting, true, true, 0, 0};
    if (!healthy) return {ServiceState::Failed, true, true, 0, 1};
    return {ServiceState::Running, true, true, 0, 0};
}

bool request_enabled(bool) { return false; }

}
