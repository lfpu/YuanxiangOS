#include "../../kernel/process/standard_streams.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using namespace YuanxiangOS::Process;
namespace T = YuanxiangOS::Process::Tty;
namespace S = YuanxiangOS::UserABI::Stdio;

int main() {
    constexpr uint32_t producer = 100, consumer = 101;
    T::Endpoint input_master{}, input_slave{}, output_master{}, output_slave{};
    T::Endpoint error_master{}, error_slave{}, pipe_master{}, pipe_slave{};
    assert(T::create(0, producer, input_master, input_slave) == T::Result::Ok);
    assert(T::create(0, producer, error_master, error_slave) == T::Result::Ok);
    assert(T::create(producer, consumer, pipe_master, pipe_slave) == T::Result::Ok);
    assert(T::create(0, consumer, output_master, output_slave) == T::Result::Ok);
    StandardStreams source{}, sink{};
    assert(!source.bind(producer, input_slave, pipe_master, error_slave));
    assert(!source.bind(producer, pipe_master, input_slave, error_slave, true));
    assert(!source.bind(producer, input_slave, pipe_master, pipe_master, true));
    assert(!source.bind(consumer, pipe_slave, pipe_master, output_slave, true));
    assert(!source.configured);
    assert(source.bind(producer, input_slave, pipe_master, error_slave, true));
    assert(sink.bind(consumer, pipe_slave, output_slave, output_slave));
    assert(!source.resolve(S::Stdout, S::Readable));
    assert(!sink.resolve(S::Stdin, S::Writable));
    std::puts("[PASS] Trusted pipe binding, default denial and descriptor isolation");
    uint32_t transferred{};
    char block[T::TransferCapacity]{};
    char received[T::TransferCapacity]{};
    std::memset(block, 'P', sizeof(block));
    for (uint32_t i = 0; i < T::QueueCapacity / T::TransferCapacity; ++i) {
        assert(T::write(producer, source.resolve(S::Stdout, S::Writable), block, sizeof(block), transferred) == T::Result::Ok);
        assert(transferred == sizeof(block));
    }
    assert(T::write(producer, pipe_master, block, sizeof(block), transferred) == T::Result::WouldBlock);
    assert(T::read(consumer, pipe_slave, received, sizeof(received), transferred) == T::Result::Ok);
    assert(transferred == sizeof(received) && !std::memcmp(block, received, sizeof(block)));
    assert(T::write(producer, pipe_master, block, sizeof(block), transferred) == T::Result::Ok);
    std::puts("[PASS] Direct pipeline transport, bounded backpressure and recovery");
    assert(source.close(producer, S::Stdout) == T::Result::Ok);
    for (uint32_t i = 0; i < T::QueueCapacity / T::TransferCapacity; ++i) {
        assert(T::read(consumer, pipe_slave, received, sizeof(received), transferred) == T::Result::Ok);
        assert(transferred == sizeof(received) && !std::memcmp(block, received, sizeof(block)));
    }
    assert(T::read(consumer, pipe_slave, received, sizeof(received), transferred) == T::Result::Ok && transferred == 0);
    T::release_owner(producer);
    T::release_owner(consumer);
    T::release_owner(0);
    assert(T::statistics().active_sessions == 0);
    assert(T::statistics().active_endpoints == 0);
    std::puts("[PASS] Producer EOF, queued data preservation and exact resource reclamation");
    std::puts("[PASS] Pipeline streams host acceptance 3/3");
}
