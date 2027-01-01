#include "../../kernel/platform/ap_startup_sequence.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::ApStartup;

namespace {
unsigned calls = 0;
unsigned fail_at = 0;
uint32_t current_stage = 1;
bool complete = true;

bool send(Ipi::Kind kind) {
    ++calls;
    assert((calls == 1 && kind == Ipi::Kind::Init) ||
           (calls == 3 && kind == Ipi::Kind::Sipi));
    return calls != fail_at;
}
bool delay(uint32_t ticks) {
    ++calls;
    assert(calls == 2 || calls == 4);
    assert(ticks == 2);
    return calls != fail_at;
}
bool wait_parked(uint32_t ticks) {
    ++calls;
    assert(calls == 5 && ticks == 100);
    if (calls == fail_at) return false;
    if (complete) current_stage = 4;
    return true;
}
uint32_t stage() { return current_stage; }
}

int main() {
    const StartupOperations ops{send, delay, wait_parked, stage};
    assert(run_sequence(ops, false) == SequenceResult::Rejected);
    assert(calls == 0);
    current_stage = 0;
    assert(run_sequence(ops, true) == SequenceResult::Rejected);
    assert(calls == 0);
    current_stage = 4;
    assert(run_sequence(ops, true) == SequenceResult::Rejected);
    assert(calls == 0);
    const SequenceResult failures[] = {SequenceResult::InitFailed,
        SequenceResult::InitDelayFailed, SequenceResult::StartupFailed,
        SequenceResult::StartupDelayFailed, SequenceResult::HandshakeFailed};
    for (unsigned i = 1; i <= 5; ++i) {
        calls = 0; fail_at = i; current_stage = 1;
        assert(run_sequence(ops, true) == failures[i - 1]);
        assert(calls == i);
    }
    calls = 0; fail_at = 0; current_stage = 1; complete = false;
    assert(run_sequence(ops, true) == SequenceResult::HandshakeFailed);
    assert(calls == 5);
    calls = 0; current_stage = 1; complete = true;
    assert(run_sequence(ops, true) == SequenceResult::Parked);
    assert(calls == 5 && current_stage == 4);
    std::puts("[PASS] One-shot AP startup sequencing, five failure boundaries, unarmed rejection and parked handshake");
}
