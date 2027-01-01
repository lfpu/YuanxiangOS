#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/tls/wait_policy.h"

using namespace YuanxiangOS::Web::TLS;
using Result = WaitPolicy::Result;
namespace N = YuanxiangOS::UserABI::Network;

struct Fixture {
    uint32_t now = 100;
    uint32_t advance = 0;
    uint32_t mask = 0;
    uint32_t timeout = 0;
    unsigned calls = 0;
    int32_t events = N::Readable;
};

static uint32_t ticks(void* context) {
    return static_cast<Fixture*>(context)->now;
}

static int32_t wait_event(void* context, uint32_t mask, uint32_t timeout) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.calls;
    f.mask = mask;
    f.timeout = timeout;
    f.now += f.advance;
    return f.events;
}

int main() {
    Fixture f;
    WaitPolicy policy({ticks, wait_event}, &f);
    const Deadline deadline(100, 300);
    assert(policy.wait(N::Readable, deadline) == Result::Ready);
    assert(f.calls == 1 && f.mask == N::Readable && f.timeout == 300);
    f.now = 150;
    f.events = N::Writable;
    assert(policy.wait(N::Writable, deadline) == Result::Ready);
    assert(f.calls == 2 && f.timeout == 250);
    puts("[PASS] Read/write readiness without extending deadline");

    f.events = N::Readable | N::Disconnected;
    assert(policy.wait(N::Readable, deadline) == Result::Ready);
    f.events = N::Writable | N::Disconnected;
    assert(policy.wait(N::Writable, deadline) == Result::Disconnected);
    f.events = N::Disconnected;
    assert(policy.wait(N::Readable, deadline) == Result::Disconnected);
    puts("[PASS] Buffered data preserved after peer FIN");

    f.events = 0;
    assert(policy.wait(N::Readable, deadline) == Result::Timeout);
    f.events = N::TimedOut;
    assert(policy.wait(N::Readable, deadline) == Result::Failed);
    f.events = N::Writable;
    assert(policy.wait(N::Readable, deadline) == Result::Failed);
    puts("[PASS] Empty events, transport errors and unexpected readiness");

    f.now = 399;
    f.advance = 1;
    f.events = N::Readable;
    assert(policy.wait(N::Readable, deadline) == Result::Timeout);
    const unsigned calls = f.calls;
    assert(policy.wait(N::Readable, deadline) == Result::Timeout);
    assert(f.calls == calls);
    puts("[PASS] Expiry takes precedence over late readiness");

    WaitPolicy missing({}, nullptr);
    assert(missing.wait(N::Readable, deadline) == Result::Failed);
    assert(policy.wait(0, deadline) == Result::Failed);
    assert(policy.wait(N::Readable | N::Writable, deadline) == Result::Failed);
    assert(f.calls == calls);
    puts("[PASS] Invalid operations rejected before waiting");

    f.now = UINT32_MAX - 5;
    f.advance = 8;
    f.events = N::Readable;
    const Deadline wrapped(f.now, 20);
    assert(policy.wait(N::Readable, wrapped) == Result::Ready);
    assert(f.timeout == 20 && wrapped.remaining(f.now) == 12);
    puts("[PASS] Wait across tick wraparound");
    puts("TLS wait policy: PASS 6/6");
    return 0;
}
