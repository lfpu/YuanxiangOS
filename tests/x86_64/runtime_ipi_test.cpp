#include "../../kernel/platform/runtime_ipi.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::RuntimeIpi;

int main() {
    Command command{};
    for (uint32_t id = 1; id < 8; ++id) {
        const uint32_t destination = id * 17;
        assert(encode(0, destination, id, ProbeVector, 1u << id, command));
        assert(command.high == destination << 24);
        assert(command.low == 0xe0);
        assert(encode(0, destination, id, TlbVector, 0xff, command));
        assert(command.high == destination << 24);
        assert(command.low == 0xe1);
    }
    assert(encode(17, 0, 0, ProbeVector, 1, command));
    assert(command.high == 0 && command.low == ProbeVector);
    std::puts("[PASS] Directed xAPIC runtime IPI encoding; sparse IDs and BSP destination");

    for (uint32_t vector = 0; vector <= 256; ++vector) {
        if (valid_vector(vector)) continue;
        Command rejected{0x12345678, 0x87654321};
        assert(!encode(0, 1, 1, vector, 2, rejected));
        assert(rejected.high == 0x12345678 && rejected.low == 0x87654321);
    }
    std::puts("[PASS] All non-runtime vectors rejected; output unchanged on rejection");

    assert(!encode(0, 1, 8, ProbeVector, 0xff, command));
    assert(!encode(0, 1, UINT32_MAX, ProbeVector, 0xff, command));
    assert(!encode(0, 0xff, 1, ProbeVector, 2, command));
    assert(!encode(0, 0x100, 1, ProbeVector, 2, command));
    assert(!encode(0xff, 1, 1, ProbeVector, 2, command));
    assert(!encode(0x100, 1, 1, ProbeVector, 2, command));
    assert(!encode(1, 1, 1, ProbeVector, 2, command));
    assert(!encode(0, 1, 1, ProbeVector, 0, command));
    assert(!encode(0, 1, 1, ProbeVector, 1, command));
    assert(!encode(0, 1, 1, ProbeVector, 0x102, command));
    std::puts("[PASS] Invalid target, broadcast, self-delivery and unready receiver rejected");

    assert(delivery_idle(0));
    assert(delivery_idle(ProbeVector));
    assert(!delivery_idle(DeliveryPending));
    assert(!delivery_idle(DeliveryPending | ProbeVector));
    assert(!delivery_idle(UINT32_MAX));
    std::puts("[PASS] ICR delivery status and invalid-register rejection");
    std::puts("[PASS] Runtime IPI encoding host acceptance 4/4");
}
