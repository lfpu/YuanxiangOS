// Listener authorization remains supervisor-owned; multiple services do not share listener ownership.
#include "socket_service.h"
#include "listener_authority.h"
#include "adapter.h"
#include "../../../sdk/include/yuanxiangos/network.h"

extern "C" {
#include "lwip/tcp.h"
#include "lwip/pbuf.h"
}

namespace YuanxiangOS::Net::Sockets {
namespace {
namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;
enum class State { Free, Open, Connecting, Connected, PeerClosed, Failed, Listening };
struct Endpoint {
    uint32_t owner;
    uint32_t generation;
    uint32_t pending_listener;
    State state;
    struct tcp_pcb* pcb;
    uint32_t head;
    uint32_t count;
    uint8_t buffer[BufferCapacity];
};
static_assert(BufferCapacity >= TCP_WND, "Socket receive buffer must accommodate the advertised TCP window");
Endpoint endpoints[Capacity] = {};
ListenerAuthority listener_authority;
constexpr unsigned PendingCapacity = 2;
constexpr uint32_t AllEvents=N::Readable | N::Writable | N::Disconnected | N::Acceptable;
EventSink event_sink=nullptr;

uint32_t handle_of(const Endpoint* endpoint) {
    return (endpoint->generation << 4) | (static_cast<uint32_t>(endpoint - endpoints) + 1u);
}

void notify(uint32_t handle,uint32_t events) noexcept {
    if (event_sink && handle) event_sink(handle,events);
}

void notify_endpoint(const Endpoint& endpoint,uint32_t events) noexcept {
    if (!endpoint.owner || endpoint.state==State::Free) return;
    if (endpoint.pending_listener) notify(endpoint.pending_listener,N::Acceptable);
    else notify(handle_of(&endpoint),events);
}

err_t sent(void* context,struct tcp_pcb*,uint16_t bytes) {
    const auto* endpoint=static_cast<Endpoint*>(context);
    if (endpoint && bytes) notify_endpoint(*endpoint,N::Writable);
    return ERR_OK;
}

Endpoint* lookup(uint32_t owner, uint32_t handle) {
    if (!owner || !handle || handle > 0x7fffffffu) return nullptr;
    const uint32_t slot = handle & 15u;
    if (!slot || slot > Capacity) return nullptr;
    auto& endpoint = endpoints[slot - 1];
    if (endpoint.state == State::Free || endpoint.pending_listener || endpoint.owner != owner ||
        endpoint.generation != (handle >> 4)) return nullptr;
    return &endpoint;
}

void failed(void* context, err_t) {
    auto* endpoint = static_cast<Endpoint*>(context);
    if (!endpoint) return;
    endpoint->pcb = nullptr;
    endpoint->state = State::Failed;
    notify_endpoint(*endpoint,N::Disconnected);
}

err_t connected(void* context, struct tcp_pcb*, err_t error) {
    auto* endpoint = static_cast<Endpoint*>(context);
    if (!endpoint) return ERR_VAL;
    if (error == ERR_OK) {
        endpoint->state = State::Connected;
        notify_endpoint(*endpoint,N::Writable);
    }
    return error;
}

err_t receive(void* context, struct tcp_pcb*, struct pbuf* packet, err_t error) {
    auto* endpoint = static_cast<Endpoint*>(context);
    if (error != ERR_OK) return error;
    if (!endpoint) return ERR_VAL;
    if (!packet) {
        endpoint->state = State::PeerClosed;
        notify_endpoint(*endpoint,N::Disconnected);
        return ERR_OK;
    }
    const uint32_t length = packet->tot_len;
    if (length > BufferCapacity - endpoint->count) return ERR_MEM;
    uint32_t offset = 0;
    for (const struct pbuf* part = packet; part; part = part->next) {
        const auto* source = static_cast<const uint8_t*>(part->payload);
        for (uint32_t i = 0; i != part->len; ++i) {
            endpoint->buffer[(endpoint->head + endpoint->count + offset) % BufferCapacity] = source[i];
            ++offset;
        }
    }
    endpoint->count += length;
    pbuf_free(packet);
    if (length) notify_endpoint(*endpoint,N::Readable);
    // Advertise consumed bytes only when the application reads them.
    return ERR_OK;
}

void destroy(Endpoint& endpoint) {
    const uint32_t closing_handle=handle_of(&endpoint);
    const bool exposed=endpoint.owner && !endpoint.pending_listener && endpoint.state!=State::Free;
    if (endpoint.state == State::Listening) {
        const uint32_t listener_handle = handle_of(&endpoint);
        for (auto& child : endpoints) {
            if (child.pending_listener == listener_handle && child.owner == endpoint.owner) {
                destroy(child);
            }
        }
        if (endpoint.pcb) {
            tcp_accept(endpoint.pcb, nullptr);
            tcp_arg(endpoint.pcb, nullptr);
            tcp_close(endpoint.pcb);
            endpoint.pcb = nullptr;
        }
    }
    if (endpoint.pcb) {
        tcp_arg(endpoint.pcb, nullptr);
        tcp_err(endpoint.pcb, nullptr);
        tcp_recv(endpoint.pcb, nullptr);
        tcp_sent(endpoint.pcb, nullptr);
        tcp_abort(endpoint.pcb);
    }
    endpoint.pcb = nullptr;
    endpoint.owner = 0;
    endpoint.pending_listener = 0;
    endpoint.state = State::Free;
    endpoint.head = endpoint.count = 0;
    volatile uint8_t* buffer = endpoint.buffer;
    for (unsigned i = 0; i != BufferCapacity; ++i) buffer[i] = 0;
    if (exposed) notify(closing_handle,AllEvents);
}
}

void set_event_sink(EventSink sink) noexcept {
    event_sink=sink;
}

static err_t incoming(void* context, struct tcp_pcb* pcb, err_t error) {
    auto* listener = static_cast<Endpoint*>(context);
    if (!pcb) return ERR_VAL;
    if (!listener || listener->state != State::Listening || error != ERR_OK) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    const uint32_t parent = handle_of(listener);
    unsigned pending = 0;
    Endpoint* available = nullptr;
    for (auto& endpoint : endpoints) {
        if (endpoint.pending_listener == parent && endpoint.owner == listener->owner) ++pending;
        if (!available && endpoint.state == State::Free && endpoint.generation<MaxGeneration) available = &endpoint;
    }
    if (pending >= PendingCapacity || !available) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    ++available->generation;
    available->owner = listener->owner;
    available->pending_listener = parent;
    available->state = State::Connected;
    available->pcb = pcb;
    available->head = available->count = 0;
    tcp_arg(pcb, available);
    tcp_err(pcb, failed);
    tcp_recv(pcb, receive);
    tcp_sent(pcb, sent);
    notify(parent,N::Acceptable);
    return ERR_OK;
}

bool authorize_listener(uint32_t owner, uint16_t port) {
    return listener_authority.grant(owner, port);
}

bool listener_active(uint32_t owner, uint16_t port) {
    if (!listener_authority.permits(owner, port)) return false;
    for (const auto& endpoint : endpoints) {
        if (endpoint.owner == owner && endpoint.state == State::Listening && endpoint.pcb &&
            endpoint.pcb->local_port == port) return true;
    }
    return false;
}
int32_t listen(uint32_t owner, uint32_t handle, uint16_t port) {
    if (!listener_authority.permits(owner, port)) return U::PermissionDenied;
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if (!port || endpoint->state != State::Open || !endpoint->pcb) return U::InvalidArgument;
    if (!Lwip::connected() || !Lwip::address()) return N::NetworkUnavailable;
    // Exclusive live listener ownership remains enforced independently of
    // TCP protocol-owned closing connections from earlier service instances.
    for (const auto& existing : endpoints) {
        if (existing.state == State::Listening && existing.pcb &&
            existing.pcb->local_port == port) return N::ConnectionFailed;
    }
    ip_addr_t local = {};
    ip_addr_set_ip4_u32(&local, lwip_htonl(Lwip::address()));
    // Enable address reuse only after the kernel-owned listener grant and
    // exclusive live listener checks. No user-controlled socket option API.
    ip_set_option(endpoint->pcb, SOF_REUSEADDR);
    const err_t bound = tcp_bind(endpoint->pcb, &local, port);
    if (bound != ERR_OK) {
        ip_reset_option(endpoint->pcb, SOF_REUSEADDR);
        return N::ConnectionFailed;
    }
    err_t error = ERR_OK;
    struct tcp_pcb* listener = tcp_listen_with_backlog_and_err(endpoint->pcb, PendingCapacity, &error);
    if (!listener) {
        ip_reset_option(endpoint->pcb, SOF_REUSEADDR);
        return error == ERR_MEM ? N::NoResources : N::ConnectionFailed;
    }
    endpoint->pcb = listener;
    endpoint->state = State::Listening;
    tcp_arg(listener, endpoint);
    tcp_accept(listener, incoming);
    return 0;
}

int32_t accept(uint32_t owner, uint32_t handle) {
    auto* listener = lookup(owner, handle);
    // Preserve the original ABI: an unprivileged caller must receive
    // PermissionDenied before any listener-state validation.
    if (!listener || !listener_authority.has_owner(owner)) return U::PermissionDenied;
    if (listener->state != State::Listening) return U::InvalidArgument;
    if (!listener->pcb || !listener_authority.permits(owner, listener->pcb->local_port))
        return U::PermissionDenied;
    for (auto& child : endpoints) {
        if (child.owner != owner || child.pending_listener != handle) continue;
        if (child.state == State::Failed) {
            destroy(child);
            continue;
        }
        child.pending_listener = 0;
        return static_cast<int32_t>(handle_of(&child));
    }
    return U::WouldBlock;
}

int32_t open(uint32_t owner) {
    if (!owner) return U::InvalidArgument;
    if (!Lwip::ready() || !Lwip::connected() || !Lwip::address()) return N::NetworkUnavailable;
    for (unsigned i = 0; i != Capacity; ++i) {
        auto& endpoint = endpoints[i];
        // Exhausted generations permanently retire the endpoint slot.
        // Never recycle a handle that an old event or user may retain.
        if (endpoint.state != State::Free || endpoint.generation==MaxGeneration) continue;
        endpoint.pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
        if (!endpoint.pcb) return N::NoResources;
        ++endpoint.generation;
        endpoint.owner = owner;
        endpoint.state = State::Open;
        endpoint.head = endpoint.count = 0;
        tcp_arg(endpoint.pcb, &endpoint);
        tcp_err(endpoint.pcb, failed);
        tcp_recv(endpoint.pcb, receive);
        tcp_sent(endpoint.pcb, sent);
        return static_cast<int32_t>((endpoint.generation << 4) | (i + 1u));
    }
    return N::NoResources;
}

int32_t connect(uint32_t owner, uint32_t handle, uint32_t address, uint16_t port) {
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if (endpoint->state == State::Connecting) return U::WouldBlock;
    if (endpoint->state == State::Connected) return 0;
    if (endpoint->state != State::Open || !endpoint->pcb) return N::ConnectionFailed;
    // A failed listener setup may leave reuse enabled on an open PCB.
    // Never carry listener-specific address reuse into an outbound connect.
    ip_reset_option(endpoint->pcb, SOF_REUSEADDR);
    const unsigned first = address >> 24;
    if (!port || !first || first == 127 || first >= 224) return U::InvalidArgument;
    ip_addr_t ip = {};
    ip_addr_set_ip4_u32(&ip, lwip_htonl(address));
    const err_t result = tcp_connect(endpoint->pcb, &ip, port, connected);
    if (result != ERR_OK) return result == ERR_MEM ? N::NoResources : N::ConnectionFailed;
    endpoint->state = State::Connecting;
    return U::WouldBlock;
}

#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
uint32_t fixture_connected_handle(uint32_t owner) {
    if (!owner) return 0;
    for (const auto& endpoint : endpoints) {
        if (endpoint.owner == owner && !endpoint.pending_listener &&
            endpoint.state == State::Connected && endpoint.pcb)
            return handle_of(&endpoint);
    }
    return 0;
}
#endif

int32_t peer(uint32_t owner, uint32_t handle, uint32_t& address, uint32_t& port) {
    address = 0;
    port = 0;
    const auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if ((endpoint->state != State::Connected && endpoint->state != State::PeerClosed) || !endpoint->pcb)
        return N::ConnectionFailed;
    const auto* pcb = endpoint->pcb;
    const uint32_t remote = lwip_ntohl(ip_addr_get_ip4_u32(&pcb->remote_ip));
    if (!remote || !pcb->remote_port) return N::ConnectionFailed;
    address = remote;
    port = pcb->remote_port;
    return 0;
}
int32_t events(uint32_t owner, uint32_t handle) {
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if (endpoint->state == State::Listening) {
        for (const auto& child : endpoints) {
            if (child.owner == owner && child.pending_listener == handle &&
                (child.state == State::Connected || child.state == State::PeerClosed)) return N::Acceptable;
        }
        return 0;
    }
    uint32_t result = endpoint->count ? N::Readable : 0;
    if (endpoint->state == State::Connected && endpoint->pcb && tcp_sndbuf(endpoint->pcb)) result |= N::Writable;
    if (endpoint->state == State::Failed || endpoint->state == State::PeerClosed) result |= N::Disconnected;
    return static_cast<int32_t>(result);
}

int32_t peek(uint32_t owner, uint32_t handle, uint8_t* output, uint32_t bytes) {
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if (!output || !bytes || bytes > N::MaxTransfer) return U::InvalidArgument;
    if (!endpoint->count) {
        if (endpoint->state == State::PeerClosed) return 0;
        if (endpoint->state == State::Failed) return N::ConnectionFailed;
        return U::WouldBlock;
    }
    const uint32_t length = bytes < endpoint->count ? bytes : endpoint->count;
    for (uint32_t i = 0; i != length; ++i) output[i] = endpoint->buffer[(endpoint->head + i) % BufferCapacity];
    return static_cast<int32_t>(length);
}

int32_t consume(uint32_t owner, uint32_t handle, uint32_t bytes) {
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if (bytes > endpoint->count) return U::InvalidArgument;
    endpoint->head = (endpoint->head + bytes) % BufferCapacity;
    endpoint->count -= bytes;
    if (endpoint->pcb && bytes) tcp_recved(endpoint->pcb, static_cast<uint16_t>(bytes));
    return static_cast<int32_t>(bytes);
}

int32_t write(uint32_t owner, uint32_t handle, const uint8_t* input, uint32_t bytes) {
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if (!input || !bytes || bytes > N::MaxTransfer) return U::InvalidArgument;
    if (endpoint->state != State::Connected || !endpoint->pcb) return N::ConnectionFailed;
    uint32_t length = tcp_sndbuf(endpoint->pcb);
    if (length > bytes) length = bytes;
    if (!length) return U::WouldBlock;
    const err_t result = tcp_write(endpoint->pcb, input, static_cast<uint16_t>(length), TCP_WRITE_FLAG_COPY);
    if (result == ERR_MEM) return U::WouldBlock;
    if (result != ERR_OK) return N::ConnectionFailed;
    tcp_output(endpoint->pcb);
    return static_cast<int32_t>(length);
}

int32_t finish(uint32_t owner, uint32_t handle) {
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    if ((endpoint->state != State::Connected && endpoint->state != State::PeerClosed) || !endpoint->pcb)
        return N::ConnectionFailed;
    auto* pcb = endpoint->pcb;
    // No successful graceful close with unconsumed request bytes.
    if (endpoint->count || pcb->refused_data) return U::InvalidArgument;
    // Preserve endpoint ownership until all queued response bytes are acknowledged.
    if (tcp_sndqueuelen(pcb)) return U::WouldBlock;
    tcp_arg(pcb, nullptr);
    tcp_err(pcb, nullptr);
    tcp_recv(pcb, nullptr);
    tcp_sent(pcb, nullptr);
    const err_t result = tcp_close(pcb);
    if (result != ERR_OK) {
        // The pinned lwIP contract retains PCB ownership on failure.
        // Abort rather than retry with a partially closed receive side.
        destroy(*endpoint);
        return N::ConnectionFailed;
    }
    // ERR_OK transfers ownership to lwIP. Never dereference or abort this PCB.
    endpoint->pcb = nullptr;
    destroy(*endpoint);
    return 0;
}

int32_t close(uint32_t owner, uint32_t handle) {
    auto* endpoint = lookup(owner, handle);
    if (!endpoint) return U::PermissionDenied;
    destroy(*endpoint);
    return 0;
}

unsigned active_count(uint32_t owner) {
    unsigned count = 0;
    if (!owner) return count;
    for (const auto& endpoint : endpoints) {
        if (endpoint.state != State::Free && endpoint.owner == owner) ++count;
    }
    return count;
}

void release_owner(uint32_t owner) {
    if (!owner) return;
    listener_authority.release(owner);
    for (auto& endpoint : endpoints) {
        if (endpoint.state != State::Free && endpoint.owner == owner) destroy(endpoint);
    }
}

}
