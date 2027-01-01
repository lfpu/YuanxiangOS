#include "../../kernel/platform/runtime_ipi_mailbox.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <type_traits>

using namespace YuanxiangOS::Platform::RuntimeIpi;
using YuanxiangOS::Sync::cpu_relax;

static_assert(!std::is_copy_constructible_v<Mailbox>);
static_assert(!std::is_move_constructible_v<Mailbox>);

static void check_protocol() {
    Mailbox box;
    Request request{};
    uint64_t generation = 99;
    assert(!box.receive(ProbeVector, request));
    assert(!box.completed(0));
    assert(!box.publish(0x80, 0, 0, generation));
    assert(!box.publish(ProbeVector, 0x1000, 0, generation));
    assert(!box.publish(ProbeVector, 0, 0x1000, generation));
    assert(!box.publish(TlbVector, 0, 0x1000, generation));
    assert(!box.publish(TlbVector, 0x1001, 0x1000, generation));
    assert(!box.publish(TlbVector, 0x1000, 0, generation));
    assert(!box.publish(TlbVector, 0x1000, 0x1001, generation));
    assert(!box.publish(TlbVector, 0x1000, 0x0000800000000000ULL, generation));
    assert(generation == 99);
    assert(box.publish(ProbeVector, 0, 0, generation) && generation == 1);
    assert(!box.completed(1));
    assert(!box.publish(ProbeVector, 0, 0, generation));
    assert(!box.receive(TlbVector, request));
    assert(box.receive(ProbeVector, request));
    assert(request.generation == 1 && request.vector == ProbeVector);
    assert(!box.acknowledge(TlbVector, 1));
    assert(!box.acknowledge(ProbeVector, 0));
    assert(!box.acknowledge(ProbeVector, 2));
    assert(box.acknowledge(ProbeVector, 1));
    assert(box.completed(1));
    assert(!box.acknowledge(ProbeVector, 1));
    assert(!box.receive(ProbeVector, request));
    assert(box.publish(TlbVector, 0x2000, 0x8000000000ULL, generation) && generation == 2);
    assert(!box.completed(1));
    assert(!box.acknowledge(ProbeVector, 1));
    assert(box.receive(TlbVector, request));
    assert(request.generation == 2 && request.directory == 0x2000 && request.address == 0x8000000000ULL);
    assert(box.acknowledge(TlbVector, 2));
    assert(box.completed(2));
    std::puts("[PASS] Mailbox publication, vector validation, generation and duplicate rejection");
}

static void check_abandonment() {
    Mailbox box;
    Request request{};
    uint64_t generation = 0;
    assert(box.publish(ProbeVector, 0, 0, generation));
    box.abandon();
    assert(box.abandoned());
    assert(!box.completed(generation));
    assert(!box.publish(ProbeVector, 0, 0, generation));
    assert(box.receive(ProbeVector, request));
    assert(box.acknowledge(ProbeVector, request.generation));
    assert(box.acknowledged_generation() == 1);
    assert(!box.completed(1));
    assert(!box.publish(ProbeVector, 0, 0, generation));
    std::puts("[PASS] Timeout abandonment remains irreversible after late acknowledgment");
}

static void check_publication() {
    Mailbox box;
    constexpr uint64_t rounds = 100000;
    std::thread receiver([&] {
        for (uint64_t n = 1; n <= rounds; ++n) {
            Request request{};
            while (!box.receive(TlbVector, request)) cpu_relax();
            assert(request.generation == n);
            assert(request.directory == 0x4000);
            assert(request.address == (n << 12));
            assert(box.acknowledge(TlbVector, n));
        }
    });
    for (uint64_t n = 1; n <= rounds; ++n) {
        uint64_t generation = 0;
        assert(box.publish(TlbVector, 0x4000, n << 12, generation));
        assert(generation == n);
        while (!box.completed(generation)) cpu_relax();
    }
    receiver.join();
    assert(box.published_generation() == rounds);
    assert(box.acknowledged_generation() == rounds);
    std::puts("[PASS] 100000 concurrent request/acknowledgment round trips");
}

int main() {
    check_protocol();
    check_abandonment();
    check_publication();
    std::puts("[PASS] Runtime IPI mailbox host acceptance 3/3");
}
