#include "../../kernel/services/service_audit.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Services::Audit;

int main() {
    Buffer buffer;
    Record output{};
    assert(buffer.count() == 0);
    assert(buffer.overwritten() == 0);
    assert(buffer.sequence() == 0);
    assert(!buffer.read(0, output));
    buffer.append(123, Origin::ServiceSyscall, Operation::Disable, 7, 1, -13);
    assert(buffer.count() == 1 && buffer.sequence() == 1);
    assert(buffer.read(0, output));
    assert(output.sequence == 1 && output.monotonic_ms == 123);
    assert(output.origin == Origin::ServiceSyscall);
    assert(output.operation == Operation::Disable);
    assert(output.pid == 7 && output.target == 1 && output.result == -13);
    buffer.append(124, Origin::CompatibilitySyscall, Operation::Enable, 8, 1, 0);
    assert(buffer.read(1, output));
    assert(output.origin == Origin::CompatibilitySyscall && output.result == 0);
    buffer.append(125, Origin::ServiceSyscall, Operation::InvalidControl, 9, 0x100000001ULL, -22);
    assert(buffer.read(2, output) && output.target == 0x100000001ULL && output.result == -22);
    for (uint32_t i = 0; i < Capacity + 10; ++i)
        buffer.append(200 + i, Origin::LocalSerial, Operation::Inspect, 0, 1, 0);
    assert(buffer.count() == Capacity);
    assert(buffer.sequence() == Capacity + 13);
    assert(buffer.overwritten() == 13);
    assert(buffer.read(0, output));
    assert(output.sequence == 14 && output.monotonic_ms == 210);
    for (uint32_t i = 0; i < Capacity; ++i) {
        assert(buffer.read(i, output));
        assert(output.sequence == 14 + i);
        assert(output.origin == Origin::LocalSerial && output.pid == 0);
        assert(output.operation == Operation::Inspect && output.result == 0);
    }
    assert(!buffer.read(Capacity, output));
    assert(output.sequence == 0);
    std::puts("PASS: bounded service audit, request results, full-width IDs, chronological order and overwrite accounting");
    return 0;
}
