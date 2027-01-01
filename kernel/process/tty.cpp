#include "tty.h"
#include "tty_queue.h"

namespace YuanxiangOS::Process::Tty {
namespace {

struct Port {
    Endpoint token;
    uint32_t owner;
};

struct Session {
    bool active;
    Port ports[2];
    Queue<QueueCapacity> incoming[2];
    Dimensions dimensions;
    uint64_t resize_sequence;
};

Session sessions[MaxSessions]{};
uint64_t next_token = 1;
uint64_t created_sessions = 0;
uint64_t reclaimed_sessions = 0;
EventSink event_sink = nullptr;

void notify(Endpoint endpoint, uint32_t events) noexcept {
    if (endpoint && event_sink) event_sink(endpoint, events);
}

void increment(uint64_t& value) {
    if (value != UINT64_MAX) ++value;
}

struct Reference {
    Session* session;
    uint32_t side;
};

Result resolve(uint32_t owner, Endpoint endpoint, Reference& output) {
    output = {};
    if (!endpoint || endpoint > MaxEndpointToken) return Result::InvalidEndpoint;
    for (auto& session : sessions) {
        if (!session.active) continue;
        for (uint32_t side = 0; side < 2; ++side) {
            const auto& port = session.ports[side];
            if (port.token != endpoint) continue;
            if (port.owner != owner) return Result::PermissionDenied;
            output = {&session, side};
            return Result::Ok;
        }
    }
    return Result::InvalidEndpoint;
}

void close_port(Session& session, uint32_t side) {
    const Endpoint closing = session.ports[side].token;
    const Endpoint surviving = session.ports[1u - side].token;
    session.incoming[side].clear();
    session.ports[side] = {};
    notify(closing, Invalidated);
    notify(surviving, Readable | Hangup);
    if (!session.ports[0].token && !session.ports[1].token) {
        session.incoming[0].clear();
        session.incoming[1].clear();
        session.dimensions = {};
        session.resize_sequence = 0;
        session.active = false;
        increment(reclaimed_sessions);
    }
}

} // namespace

void set_event_sink(EventSink sink) noexcept {
    event_sink = sink;
}

uint32_t owner_endpoint_count(uint32_t owner) {
    uint32_t count = 0;
    for (const auto& session : sessions) {
        if (!session.active) continue;
        for (const auto& port : session.ports)
            if (port.token && port.owner == owner) ++count;
    }
    return count;
}

Result create(uint32_t master_owner, uint32_t slave_owner,
              Endpoint& master, Endpoint& slave) {
    master = InvalidEndpoint;
    slave = InvalidEndpoint;
    if (&master == &slave) return Result::InvalidArgument;
    const uint32_t master_count = owner_endpoint_count(master_owner);
    const uint32_t slave_count = owner_endpoint_count(slave_owner);
    if (master_count >= MaxOwnerEndpoints || slave_count >= MaxOwnerEndpoints ||
        (master_owner == slave_owner && master_count > MaxOwnerEndpoints - 2))
        return Result::CapacityExceeded;
    if (next_token >= MaxEndpointToken) return Result::CapacityExceeded;
    Session* available = nullptr;
    for (auto& session : sessions) {
        if (!session.active) { available = &session; break; }
    }
    if (!available) return Result::CapacityExceeded;
    available->incoming[0].clear();
    available->incoming[1].clear();
    available->dimensions = DefaultDimensions;
    available->resize_sequence = 0;
    available->ports[0] = {static_cast<Endpoint>(next_token++), master_owner};
    available->ports[1] = {static_cast<Endpoint>(next_token++), slave_owner};
    available->active = true;
    master = available->ports[0].token;
    slave = available->ports[1].token;
    increment(created_sessions);
    return Result::Ok;
}

Result peek(uint32_t owner, Endpoint endpoint, void* destination,
            uint32_t capacity, uint32_t& transferred) {
    transferred = 0;
    if ((!destination && capacity) || capacity > TransferCapacity)
        return Result::InvalidArgument;
    Reference ref{};
    const auto result = resolve(owner, endpoint, ref);
    if (result != Result::Ok) return result;
    if (!capacity) return Result::Ok;
    auto& queue = ref.session->incoming[ref.side];
    if (queue.empty())
        return ref.session->ports[1u - ref.side].token ? Result::WouldBlock : Result::Ok;
    transferred = queue.peek(static_cast<uint8_t*>(destination), capacity);
    return Result::Ok;
}

Result consume(uint32_t owner, Endpoint endpoint, uint32_t bytes) {
    if (bytes > TransferCapacity) return Result::InvalidArgument;
    Reference ref{};
    const auto result = resolve(owner, endpoint, ref);
    if (result != Result::Ok) return result;
    if (!ref.session->incoming[ref.side].consume(bytes)) return Result::InvalidArgument;
    if (bytes) notify(ref.session->ports[1u - ref.side].token, Writable);
    return Result::Ok;
}

Result read(uint32_t owner, Endpoint endpoint, void* destination,
            uint32_t capacity, uint32_t& transferred) {
    const auto result = peek(owner, endpoint, destination, capacity, transferred);
    if (result != Result::Ok || !transferred) return result;
    return consume(owner, endpoint, transferred);
}

Result write(uint32_t owner, Endpoint endpoint, const void* source,
             uint32_t bytes, uint32_t& transferred) {
    transferred = 0;
    if ((!source && bytes) || bytes > TransferCapacity)
        return Result::InvalidArgument;
    Reference ref{};
    const auto result = resolve(owner, endpoint, ref);
    if (result != Result::Ok) return result;
    if (!bytes) return Result::Ok;
    const uint32_t peer = 1u - ref.side;
    if (!ref.session->ports[peer].token) return Result::PeerClosed;
    transferred = ref.session->incoming[peer].write(static_cast<const uint8_t*>(source), bytes);
    if (transferred) notify(ref.session->ports[peer].token, Readable);
    return transferred ? Result::Ok : Result::WouldBlock;
}

Result inspect(uint32_t owner, Endpoint endpoint, EndpointInfo& output) {
    output = {};
    Reference ref{};
    const auto result = resolve(owner, endpoint, ref);
    if (result != Result::Ok) return result;
    const auto& session = *ref.session;
    const uint32_t peer = 1u - ref.side;
    output.endpoint = endpoint;
    output.owner = owner;
    output.side = ref.side == 0 ? Side::Master : Side::Slave;
    output.readable_bytes = session.incoming[ref.side].size();
    output.peer_open = session.ports[peer].token != InvalidEndpoint;
    output.writable_bytes = output.peer_open ? session.incoming[peer].available() : 0;
    output.dimensions = session.dimensions;
    output.resize_sequence = session.resize_sequence;
    return Result::Ok;
}

Result resize(uint32_t owner, Endpoint endpoint, Dimensions dimensions) {
    Reference ref{};
    const auto result = resolve(owner, endpoint, ref);
    if (result != Result::Ok) return result;
    if (ref.side != 0) return Result::PermissionDenied;
    if (!dimensions.columns || dimensions.columns > MaxColumns ||
        !dimensions.rows || dimensions.rows > MaxRows) return Result::InvalidArgument;
    if (!ref.session->ports[1].token) return Result::PeerClosed;
    auto& session = *ref.session;
    if (session.dimensions.columns == dimensions.columns &&
        session.dimensions.rows == dimensions.rows) return Result::Ok;
    session.dimensions = dimensions;
    increment(session.resize_sequence);
    return Result::Ok;
}

Result close(uint32_t owner, Endpoint endpoint) {
    Reference ref{};
    const auto result = resolve(owner, endpoint, ref);
    if (result != Result::Ok) return result;
    close_port(*ref.session, ref.side);
    return Result::Ok;
}

void release_owner(uint32_t owner) {
    for (auto& session : sessions) {
        if (!session.active) continue;
        for (uint32_t side = 0; side < 2; ++side) {
            if (session.ports[side].token && session.ports[side].owner == owner)
                close_port(session, side);
        }
    }
}

Statistics statistics() {
    Statistics output{};
    output.created_sessions = created_sessions;
    output.reclaimed_sessions = reclaimed_sessions;
    for (const auto& session : sessions) {
        if (!session.active) continue;
        ++output.active_sessions;
        for (uint32_t side = 0; side < 2; ++side) {
            if (session.ports[side].token) ++output.active_endpoints;
            output.buffered_bytes += session.incoming[side].size();
        }
    }
    return output;
}

} // namespace YuanxiangOS::Process::Tty
