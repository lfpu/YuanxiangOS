#ifndef YUANXIANGOS_PROCESS_TTY_H
#define YUANXIANGOS_PROCESS_TTY_H

#include <stdint.h>

namespace YuanxiangOS::Process::Tty {

// Three-stage pipeline: seven transports, one stderr aggregator,
// and one SSH ShellWorker control transport. Keep three spare slots
// for one ordinary CLI execution or bounded background work.
constexpr uint32_t MaxSessions = 12;
constexpr uint32_t QueueCapacity = 2048;
constexpr uint32_t TransferCapacity = 512;
constexpr uint32_t MaxOwnerEndpoints = 8;
constexpr uint32_t MaxEndpointToken = 0x7fffffffu;
constexpr uint32_t KernelOwner = 0;

using Endpoint = uint32_t;
constexpr Endpoint InvalidEndpoint = 0;

// Readiness hints, not reservations of queue contents or capacity.
constexpr uint32_t Readable = 1u << 0;
constexpr uint32_t Writable = 1u << 1;
constexpr uint32_t Hangup = 1u << 2;
// Internal invalidation must wake every waiter on the closed token.
constexpr uint32_t Invalidated = Readable | Writable | Hangup;

using EventSink = void (*)(Endpoint, uint32_t) noexcept;
// Trusted serialized context only. The sink must not reenter TTY,
// access process payloads, allocate memory or invoke the scheduler.
void set_event_sink(EventSink sink) noexcept;

enum class Result : uint8_t {
    Ok = 0,
    InvalidArgument,
    InvalidEndpoint,
    PermissionDenied,
    CapacityExceeded,
    WouldBlock,
    PeerClosed,
    Busy
};

enum class Side : uint8_t {
    Master,
    Slave
};

struct Dimensions {
    uint32_t columns;
    uint32_t rows;
};

constexpr Dimensions DefaultDimensions{80, 24};
constexpr uint32_t MaxColumns = 512;
constexpr uint32_t MaxRows = 256;

struct EndpointInfo {
    Endpoint endpoint;
    Side side;
    uint32_t owner;
    uint32_t readable_bytes;
    uint32_t writable_bytes;
    bool peer_open;
    Dimensions dimensions;
    uint64_t resize_sequence;
};

struct Statistics {
    uint32_t active_sessions;
    uint32_t active_endpoints;
    uint32_t buffered_bytes;
    uint64_t created_sessions;
    uint64_t reclaimed_sessions;
};

// Trusted serialized kernel context. Creation is atomic, with both endpoint
// tokens initially assigned to their respective owners. Owner 0 is reserved
// for kernel callers and cannot be supplied by a userspace syscall.
Result create(uint32_t master_owner, uint32_t slave_owner,
              Endpoint& master, Endpoint& slave);

// All subsequent operations require the actual calling process identity.
// Positive-length transfers are bounded by TransferCapacity.
// Empty receive queue with live peer: WouldBlock.
// Empty receive queue with closed peer: Ok with zero bytes (EOF).
Result peek(uint32_t owner, Endpoint endpoint, void* destination,
            uint32_t capacity, uint32_t& transferred);

// Consume only after the destination copy has succeeded. The caller must
// serialize peek, copy and consume without another consumer intervening.
Result consume(uint32_t owner, Endpoint endpoint, uint32_t bytes);
Result read(uint32_t owner, Endpoint endpoint, void* destination,
            uint32_t capacity, uint32_t& transferred);

// Partial writes are allowed. Full queue: WouldBlock; closed peer: PeerClosed.
Result write(uint32_t owner, Endpoint endpoint, const void* source,
             uint32_t bytes, uint32_t& transferred);

Result inspect(uint32_t owner, Endpoint endpoint, EndpointInfo& output);
Result resize(uint32_t owner, Endpoint endpoint, Dimensions dimensions);

// Closing discards data destined for the closing endpoint, but preserves
// its outgoing queued data until the surviving peer reads it or closes.
Result close(uint32_t owner, Endpoint endpoint);

// Kernel process teardown only. Never expose arbitrary owner selection to
// userspace. Repeated cleanup is safe and never creates new sessions.
void release_owner(uint32_t owner);
uint32_t owner_endpoint_count(uint32_t owner);
Statistics statistics();

} // namespace YuanxiangOS::Process::Tty
#endif
