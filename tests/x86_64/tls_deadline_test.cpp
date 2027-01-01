#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/tls/deadline.h"

using YuanxiangOS::Web::TLS::Deadline;

int main() {
    const Deadline normal(100, 300);
    assert(normal.remaining(100) == 300);
    assert(normal.remaining(101) == 299);
    assert(normal.remaining(399) == 1);
    assert(normal.expired(400));
    assert(normal.expired(401));
    puts("[PASS] Absolute deadline and exact expiry");

    const Deadline wrapped(UINT32_MAX - 10, 20);
    assert(wrapped.remaining(UINT32_MAX) == 10);
    assert(wrapped.remaining(0) == 9);
    assert(wrapped.remaining(8) == 1);
    assert(wrapped.expired(9));
    puts("[PASS] 32-bit tick wraparound");

    assert(Deadline(0, 0).expired(0));
    assert(Deadline(0, Deadline::MaxTicks + 1).expired(0));
    assert(Deadline(0, UINT32_MAX).expired(0));
    const Deadline maximum(0, Deadline::MaxTicks);
    assert(maximum.remaining(0) == Deadline::MaxTicks);
    assert(maximum.remaining(Deadline::MaxTicks - 1) == 1);
    assert(maximum.expired(Deadline::MaxTicks));
    puts("[PASS] Invalid duration and maximum budget");

    const Deadline rollback(1000, 100);
    assert(rollback.expired(999));
    assert(rollback.expired(0));
    puts("[PASS] Backward clock observation fails closed");
    puts("TLS deadline: PASS 4/4");
    return 0;
}
