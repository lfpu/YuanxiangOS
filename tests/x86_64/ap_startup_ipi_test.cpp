#include "../../kernel/platform/ap_startup_ipi.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::ApStartup::Ipi;

int main() {
    Command command{};
    assert(encode(Kind::Init, 2, 0, 2, 0x70, command));
    assert(command.high == 0x02000000u && command.low == 0x0000C500u);
    assert(encode(Kind::Sipi, 2, 0, 2, 0x70, command));
    assert(command.high == 0x02000000u && command.low == 0x00000670u);
    assert(encode(Kind::Sipi, 254, 1, 254, 0x70, command));
    assert(command.high == 0xFE000000u);
    assert(!encode(Kind::Init, 0, 0, 0, 0x70, command));
    assert(!encode(Kind::Init, 255, 0, 255, 0x70, command));
    assert(!encode(Kind::Init, 256, 0, 256, 0x70, command));
    assert(!encode(Kind::Init, 2, 255, 2, 0x70, command));
    assert(!encode(Kind::Init, 3, 0, 2, 0x70, command));
    assert(!encode(Kind::Sipi, 2, 0, 2, 0, command));
    assert(!encode(Kind::Sipi, 2, 0, 2, 0x71, command));
    assert(!encode(static_cast<Kind>(255), 2, 0, 2, 0x70, command));
    assert(command.low == 0 && command.high == 0);
    assert(delivery_idle(0));
    assert(delivery_idle(0x670));
    assert(!delivery_idle(DeliveryPending));
    assert(!delivery_idle(UINT32_MAX));
    assert(!elapsed(100, 101, InitDelayTicks));
    assert(elapsed(100, 102, InitDelayTicks));
    assert(!elapsed(100, 199, HandshakeTimeoutTicks));
    assert(elapsed(100, 200, HandshakeTimeoutTicks));
    assert(elapsed(UINT64_MAX - 1, 0, 2));
    std::puts("[PASS] Directed AP INIT/SIPI encoding, target rejection, delivery status and bounded deadline arithmetic");
}
