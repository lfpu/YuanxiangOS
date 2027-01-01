#include "service_audit.h"
#include "logging_service.h"
#include "../platform/clock_source.h"

namespace YuanxiangOS::Services::Audit {
namespace {
Buffer buffer;
}

void record(Origin origin, Operation operation, uint32_t pid,
            uint64_t target, int32_t result) {
    buffer.append(Platform::ClockSource::milliseconds(), origin, operation, pid, target, result);
    // Keep the original audit record intact. Mirror control requests and denied
    // operations into the diagnostic journal; avoid flooding it with successful reads.
    namespace L = YuanxiangOS::UserABI::Log;
    if (operation == Operation::Enable || operation == Operation::Disable ||
        operation == Operation::InvalidControl || result < 0) {
        Logging::record(result < 0 ? L::Level::Warning : L::Level::Info,
            L::Source::Audit, L::Event::ServiceRequest,
            target <= UINT32_MAX ? static_cast<uint32_t>(target) : UINT32_MAX,
            result, static_cast<uint32_t>(operation));
    }
}

uint32_t count() { return buffer.count(); }
uint64_t overwritten() { return buffer.overwritten(); }
uint64_t sequence() { return buffer.sequence(); }
bool read(uint32_t index, Record& output) { return buffer.read(index, output); }

}
