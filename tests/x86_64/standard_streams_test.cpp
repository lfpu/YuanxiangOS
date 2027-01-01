#include "../../kernel/process/standard_streams.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::Process;
namespace S = YuanxiangOS::UserABI::Stdio;
namespace T = YuanxiangOS::Process::Tty;

int main() {
    constexpr uint32_t owner = 100, foreign = 101;
    T::Endpoint master = 0, slave = 0, other_master = 0, other_slave = 0;
    assert(T::create(0, owner, master, slave) == T::Result::Ok);
    assert(T::create(0, foreign, other_master, other_slave) == T::Result::Ok);
    StandardStreams streams{};
    assert(!streams.resolve(S::Stdin, S::Readable));
    assert(!streams.bind(owner, slave, slave, other_slave));
    assert(!streams.configured);
    assert(!streams.bind(owner, master, slave, slave));
    assert(!streams.bind(0, slave, slave, slave));
    assert(streams.bind(owner, slave, slave, slave));
    assert(!streams.bind(owner, slave, slave, slave));
    assert(streams.resolve(S::Stdin, S::Readable) == slave);
    assert(streams.resolve(S::Stdout, S::Writable) == slave);
    assert(streams.resolve(S::Stderr, S::Writable) == slave);
    assert(!streams.resolve(S::Stdout, S::Readable));
    assert(!streams.resolve(S::Stdin, S::Writable));
    assert(!streams.resolve(S::Stderr, S::Readable));
    assert(!streams.resolve(3, S::Readable));
    assert(!streams.resolve(S::Stdin, 0));
    assert(!streams.resolve(S::Stdin, 0x80000000u));
    std::puts("[PASS] Atomic binding, foreign ownership rejection and descriptor direction checks");

    uint32_t transferred = 0;
    char output[8]{};
    assert(T::read(owner, streams.resolve(S::Stdin, S::Readable), output, sizeof(output), transferred) == T::Result::WouldBlock);
    assert(T::write(0, master, "abc", 3, transferred) == T::Result::Ok && transferred == 3);
    assert(T::read(owner, streams.resolve(S::Stdin, S::Readable), output, sizeof(output), transferred) == T::Result::Ok && transferred == 3);
    assert(!std::memcmp(output, "abc", 3));
    char block[T::TransferCapacity]{};
    for (uint32_t i = 0; i < T::QueueCapacity / T::TransferCapacity; ++i)
        assert(T::write(owner, streams.resolve(S::Stdout, S::Writable), block, sizeof(block), transferred) == T::Result::Ok && transferred == sizeof(block));
    assert(T::write(owner, slave, block, 1, transferred) == T::Result::WouldBlock);
    assert(T::read(0, master, output, 3, transferred) == T::Result::Ok && transferred == 3);
    assert(T::write(owner, slave, block, sizeof(block), transferred) == T::Result::Ok && transferred == 3);
    std::puts("[PASS] Standard stream transport, empty reads, bounded queues and partial writes");

    assert(streams.close(owner, S::Stdout) == T::Result::Ok);
    assert(!streams.resolve(S::Stdout, S::Writable));
    assert(streams.close(owner, S::Stdout) == T::Result::InvalidEndpoint);
    assert(streams.resolve(S::Stderr, S::Writable) == slave);
    assert(T::close(0, master) == T::Result::Ok);
    assert(T::read(owner, streams.resolve(S::Stdin, S::Readable), output, sizeof(output), transferred) == T::Result::Ok && transferred == 0);
    assert(T::write(owner, streams.resolve(S::Stderr, S::Writable), block, 1, transferred) == T::Result::PeerClosed);
    assert(streams.close(owner, S::Stdin) == T::Result::Ok);
    assert(streams.close(owner, S::Stderr) == T::Result::Ok);
    assert(T::owner_endpoint_count(owner) == 0);
    assert(T::owner_endpoint_count(foreign) == 1);
    T::release_owner(foreign);
    assert(T::close(0, other_master) == T::Result::Ok);
    assert(T::statistics().active_sessions == 0);
    assert(T::statistics().active_endpoints == 0);
    std::puts("[PASS] Alias close, EOF, peer closure and exact endpoint reclamation");
    std::puts("[PASS] Standard streams host acceptance 3/3");
}
