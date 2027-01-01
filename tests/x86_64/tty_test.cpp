#include "../../kernel/process/tty.h"
#include "../../kernel/process/tty_queue.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace T = YuanxiangOS::Process::Tty;
using T::Result;
constexpr uint32_t MasterOwner = 101;
constexpr uint32_t SlaveOwner = 202;
constexpr uint32_t ForeignOwner = 303;
static uint8_t input[T::QueueCapacity];
static uint8_t output[T::TransferCapacity];

static void test_queue() {
    T::Queue<8> queue;
    const uint8_t first[] = {0, 1, 2, 3, 4, 5};
    const uint8_t second[] = {6, 7, 8, 9, 10, 11, 12};
    uint8_t data[8]{};
    assert(queue.empty() && queue.available() == 8);
    assert(queue.write(first, sizeof(first)) == 6);
    assert(queue.peek(data, 4) == 4 && queue.size() == 6);
    assert(std::memcmp(data, first, 4) == 0);
    assert(queue.consume(4));
    assert(queue.write(second, sizeof(second)) == 6);
    assert(queue.size() == 8 && queue.available() == 0);
    assert(queue.write(second, 1) == 0);
    assert(!queue.consume(9));
    assert(queue.peek(data, sizeof(data)) == 8);
    for (uint32_t i = 0; i < sizeof(data); ++i) assert(data[i] == i + 4);
    assert(queue.consume(8) && queue.empty());
    assert(queue.write(first, 6) == 6);
    queue.clear();
    assert(queue.empty() && queue.available() == 8);
    assert(queue.peek(data, 8) == 0);
    std::puts("[PASS] TTY FIFO ordering, wraparound, peek/consume, partial writes and capacity");
}

static void test_exchange() {
    T::Endpoint master = 0, slave = 0;
    assert(T::create(MasterOwner, SlaveOwner, master, slave) == Result::Ok);
    assert(master && slave && master != slave);
    uint32_t count = 99;
    T::EndpointInfo info{};
    assert(T::inspect(MasterOwner, master, info) == Result::Ok);
    assert(info.side == T::Side::Master && info.owner == MasterOwner);
    assert(info.peer_open && info.readable_bytes == 0 && info.writable_bytes == T::QueueCapacity);
    assert(info.dimensions.columns == 80 && info.dimensions.rows == 24);
    assert(T::read(SlaveOwner, slave, output, sizeof(output), count) == Result::WouldBlock && !count);
    assert(T::write(MasterOwner, master, "abc", 3, count) == Result::Ok && count == 3);
    assert(T::write(SlaveOwner, slave, "XYZ", 3, count) == Result::Ok && count == 3);
    assert(T::peek(SlaveOwner, slave, output, 2, count) == Result::Ok && count == 2);
    assert(std::memcmp(output, "ab", 2) == 0);
    assert(T::peek(SlaveOwner, slave, output, 3, count) == Result::Ok && count == 3);
    assert(std::memcmp(output, "abc", 3) == 0);
    assert(T::consume(SlaveOwner, slave, 2) == Result::Ok);
    assert(T::read(SlaveOwner, slave, output, 3, count) == Result::Ok && count == 1 && output[0] == 'c');
    assert(T::read(MasterOwner, master, output, 3, count) == Result::Ok && count == 3);
    assert(std::memcmp(output, "XYZ", 3) == 0);
    assert(T::read(MasterOwner, master, output, 3, count) == Result::WouldBlock && !count);
    assert(T::close(MasterOwner, master) == Result::Ok);
    assert(T::close(SlaveOwner, slave) == Result::Ok);
    assert(T::statistics().active_sessions == 0);
    std::puts("[PASS] TTY bidirectional streams, independent queues and transactional reads");
}

static void test_backpressure() {
    T::Endpoint master = 0, slave = 0;
    assert(T::create(MasterOwner, SlaveOwner, master, slave) == Result::Ok);
    for (uint32_t i = 0; i < sizeof(input); ++i) input[i] = static_cast<uint8_t>(i * 29u + 17u);
    uint32_t count = 0;
    for (uint32_t offset = 0; offset < T::QueueCapacity; offset += T::TransferCapacity) {
        assert(T::write(MasterOwner, master, input + offset, T::TransferCapacity, count) == Result::Ok);
        assert(count == T::TransferCapacity);
    }
    assert(T::write(MasterOwner, master, input, 1, count) == Result::WouldBlock && !count);
    T::EndpointInfo info{};
    assert(T::inspect(MasterOwner, master, info) == Result::Ok && info.writable_bytes == 0);
    assert(T::read(SlaveOwner, slave, output, 137, count) == Result::Ok && count == 137);
    assert(std::memcmp(input, output, 137) == 0);
    assert(T::write(MasterOwner, master, input, T::TransferCapacity, count) == Result::Ok && count == 137);
    assert(T::statistics().buffered_bytes == T::QueueCapacity);
    assert(T::write(SlaveOwner, slave, "ok", 2, count) == Result::Ok && count == 2);
    assert(T::read(MasterOwner, master, output, sizeof(output), count) == Result::Ok && count == 2);
    assert(std::memcmp(output, "ok", 2) == 0);
    uint32_t position = 137;
    for (uint32_t offset = 0; offset < T::QueueCapacity; offset += T::TransferCapacity) {
        assert(T::read(SlaveOwner, slave, output, sizeof(output), count) == Result::Ok);
        assert(count == T::TransferCapacity);
        for (uint32_t i = 0; i < count; ++i)
            assert(output[i] == input[(position++) % T::QueueCapacity]);
    }
    assert(T::read(SlaveOwner, slave, output, 1, count) == Result::WouldBlock && !count);
    assert(T::statistics().buffered_bytes == 0);
    T::release_owner(MasterOwner);
    T::release_owner(SlaveOwner);
    std::puts("[PASS] TTY independent direction backpressure, partial transfer and full FIFO wraparound");
}

static void test_ownership_and_resize() {
    T::Endpoint master = 0, slave = 0;
    assert(T::create(MasterOwner, SlaveOwner, master, slave) == Result::Ok);
    uint32_t count = 99;
    T::EndpointInfo info{};
    assert(T::inspect(ForeignOwner, master, info) == Result::PermissionDenied);
    assert(!info.endpoint && !info.readable_bytes);
    assert(T::write(ForeignOwner, master, input, 1, count) == Result::PermissionDenied && !count);
    assert(T::peek(ForeignOwner, slave, output, 1, count) == Result::PermissionDenied && !count);
    assert(T::consume(ForeignOwner, slave, 0) == Result::PermissionDenied);
    assert(T::close(ForeignOwner, slave) == Result::PermissionDenied);
    assert(T::resize(ForeignOwner, master, {100, 40}) == Result::PermissionDenied);
    assert(T::resize(SlaveOwner, slave, {100, 40}) == Result::PermissionDenied);
    assert(T::resize(MasterOwner, master, {0, 40}) == Result::InvalidArgument);
    assert(T::resize(MasterOwner, master, {100, 0}) == Result::InvalidArgument);
    assert(T::resize(MasterOwner, master, {T::MaxColumns + 1, 40}) == Result::InvalidArgument);
    assert(T::resize(MasterOwner, master, {100, T::MaxRows + 1}) == Result::InvalidArgument);
    assert(T::resize(MasterOwner, master, {100, 40}) == Result::Ok);
    assert(T::inspect(SlaveOwner, slave, info) == Result::Ok);
    assert(info.dimensions.columns == 100 && info.dimensions.rows == 40 && info.resize_sequence == 1);
    assert(T::resize(MasterOwner, master, {100, 40}) == Result::Ok);
    assert(T::inspect(SlaveOwner, slave, info) == Result::Ok && info.resize_sequence == 1);
    T::release_owner(MasterOwner);
    T::release_owner(SlaveOwner);
    std::puts("[PASS] TTY endpoint ownership, foreign access rejection and bounded terminal resize");
}

static void test_close_and_eof() {
    for (uint32_t side = 0; side < 2; ++side) {
        T::Endpoint master = 0, slave = 0;
        assert(T::create(MasterOwner, SlaveOwner, master, slave) == Result::Ok);
        const auto closing = side == 0 ? master : slave;
        const auto surviving = side == 0 ? slave : master;
        const auto closing_owner = side == 0 ? MasterOwner : SlaveOwner;
        const auto surviving_owner = side == 0 ? SlaveOwner : MasterOwner;
        uint32_t count = 99;
        assert(T::write(closing_owner, closing, "final", 5, count) == Result::Ok && count == 5);
        assert(T::write(surviving_owner, surviving, "discard", 7, count) == Result::Ok && count == 7);
        assert(T::close(closing_owner, closing) == Result::Ok);
        assert(T::close(closing_owner, closing) == Result::InvalidEndpoint);
        const auto stats = T::statistics();
        assert(stats.active_sessions == 1 && stats.active_endpoints == 1);
        assert(stats.buffered_bytes == 5);
        T::EndpointInfo info{};
        assert(T::inspect(surviving_owner, surviving, info) == Result::Ok);
        assert(!info.peer_open && info.readable_bytes == 5 && !info.writable_bytes);
        assert(T::write(surviving_owner, surviving, "x", 1, count) == Result::PeerClosed && !count);
        assert(T::read(surviving_owner, surviving, output, 3, count) == Result::Ok && count == 3);
        assert(std::memcmp(output, "fin", 3) == 0);
        assert(T::read(surviving_owner, surviving, output, sizeof(output), count) == Result::Ok && count == 2);
        assert(std::memcmp(output, "al", 2) == 0);
        assert(T::read(surviving_owner, surviving, output, sizeof(output), count) == Result::Ok && !count);
        assert(T::close(surviving_owner, surviving) == Result::Ok);
        assert(T::statistics().active_sessions == 0);
        assert(T::statistics().buffered_bytes == 0);
    }
    std::puts("[PASS] TTY symmetric close, queued output drainage, EOF and peer-closed writes");
}

static void test_capacity_and_reclamation() {
    T::Endpoint masters[T::MaxSessions]{}, slaves[T::MaxSessions]{};
    const auto baseline = T::statistics();
    for (uint32_t i = 0; i < T::MaxSessions; ++i) {
        assert(T::create(10000 + i, 20000 + i, masters[i], slaves[i]) == Result::Ok);
        uint32_t count = 0;
        const uint8_t value = static_cast<uint8_t>(i + 1);
        assert(T::write(10000 + i, masters[i], &value, 1, count) == Result::Ok && count == 1);
    }
    for (uint32_t i = 0; i < T::MaxSessions; ++i) {
        assert(T::owner_endpoint_count(10000 + i) == 1);
        assert(T::owner_endpoint_count(20000 + i) == 1);
    }
    assert(T::statistics().active_sessions == T::MaxSessions);
    T::Endpoint extra_master = 99, extra_slave = 99;
    assert(T::create(400, 401, extra_master, extra_slave) == Result::CapacityExceeded);
    assert(!extra_master && !extra_slave);
    for (uint32_t i = 0; i < T::MaxSessions; ++i) {
        uint32_t count = 0;
        assert(T::read(20000 + i, slaves[i], output, 1, count) == Result::Ok && count == 1);
        assert(output[0] == i + 1);
    }
    for (uint32_t i = 0; i < T::MaxSessions; ++i) {
        T::release_owner(10000 + i);
        T::release_owner(10000 + i);
        assert(T::owner_endpoint_count(10000 + i) == 0);
    }
    assert(T::statistics().active_sessions == T::MaxSessions);
    for (uint32_t i = 0; i < T::MaxSessions; ++i) T::release_owner(20000 + i);
    assert(T::statistics().active_sessions == 0);
    assert(T::statistics().reclaimed_sessions == baseline.reclaimed_sessions + T::MaxSessions);
    assert(T::create(MasterOwner, SlaveOwner, extra_master, extra_slave) == Result::Ok);
    assert(extra_master > masters[T::MaxSessions - 1] && extra_slave > slaves[T::MaxSessions - 1]);
    uint32_t count = 99;
    assert(T::read(10000, masters[0], output, 1, count) == Result::InvalidEndpoint && !count);
    assert(T::read(SlaveOwner, extra_slave, output, 1, count) == Result::WouldBlock && !count);
    T::release_owner(MasterOwner);
    T::release_owner(SlaveOwner);
    std::puts("[PASS] TTY global session capacity, session isolation, owner cleanup and stale-token rejection");
}

static void test_argument_bounds_and_owner_limit() {
    T::Endpoint master = 0, slave = 0;
    assert(T::create(MasterOwner, SlaveOwner, master, master) == Result::InvalidArgument);
    assert(master == 0 && T::statistics().active_sessions == 0);
    assert(T::create(MasterOwner, SlaveOwner, master, slave) == Result::Ok);
    uint32_t count = 99;
    assert(T::write(MasterOwner, master, nullptr, 1, count) == Result::InvalidArgument && !count);
    assert(T::write(MasterOwner, master, input, T::TransferCapacity + 1, count) == Result::InvalidArgument && !count);
    assert(T::peek(SlaveOwner, slave, nullptr, 1, count) == Result::InvalidArgument && !count);
    assert(T::peek(SlaveOwner, slave, output, T::TransferCapacity + 1, count) == Result::InvalidArgument && !count);
    assert(T::consume(SlaveOwner, slave, 1) == Result::InvalidArgument);
    assert(T::consume(SlaveOwner, slave, T::TransferCapacity + 1) == Result::InvalidArgument);
    assert(T::write(MasterOwner, master, nullptr, 0, count) == Result::Ok && !count);
    assert(T::read(SlaveOwner, slave, nullptr, 0, count) == Result::Ok && !count);
    assert(T::read(SlaveOwner, T::InvalidEndpoint, nullptr, 0, count) == Result::InvalidEndpoint);
    assert(T::statistics().buffered_bytes == 0);
    T::release_owner(MasterOwner);
    T::release_owner(SlaveOwner);

    for (uint32_t i = 0; i < T::MaxOwnerEndpoints / 2; ++i)
        assert(T::create(MasterOwner, MasterOwner, master, slave) == Result::Ok);
    assert(T::owner_endpoint_count(MasterOwner) == T::MaxOwnerEndpoints);
    assert(T::statistics().active_sessions == T::MaxOwnerEndpoints / 2);
    assert(T::create(MasterOwner, ForeignOwner, master, slave) == Result::CapacityExceeded);
    assert(!master && !slave);
    assert(T::create(ForeignOwner, MasterOwner, master, slave) == Result::CapacityExceeded);
    assert(T::create(MasterOwner, MasterOwner, master, slave) == Result::CapacityExceeded);
    assert(T::create(T::KernelOwner, ForeignOwner, master, slave) == Result::Ok);
    assert(T::write(T::KernelOwner, master, "kernel", 6, count) == Result::Ok && count == 6);
    assert(T::read(ForeignOwner, slave, output, sizeof(output), count) == Result::Ok && count == 6);
    assert(std::memcmp(output, "kernel", 6) == 0);
    T::release_owner(MasterOwner);
    T::release_owner(ForeignOwner);
    T::release_owner(T::KernelOwner);
    assert(T::statistics().active_sessions == 0);
    std::puts("[PASS] TTY argument bounds, zero-length operations, per-owner quota and kernel endpoint ownership");
}

int main() {
    test_queue();
    test_exchange();
    test_backpressure();
    test_ownership_and_resize();
    test_close_and_eof();
    test_capacity_and_reclamation();
    test_argument_bounds_and_owner_limit();
    const auto stats = T::statistics();
    assert(stats.active_sessions == 0 && stats.active_endpoints == 0 && stats.buffered_bytes == 0);
    assert(stats.created_sessions == stats.reclaimed_sessions);
    std::puts("[PASS] TTY/PTY bounded core acceptance");
    return 0;
}
