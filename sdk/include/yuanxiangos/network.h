#ifndef YUANXIANGOS_USER_NETWORK_H
#define YUANXIANGOS_USER_NETWORK_H

#include "syscall.h"

namespace YuanxiangOS::UserABI::Network {

// Experimental native AMD64 network ABI. This is not a POSIX ABI.
// All addresses are numeric IPv4 network-order values.
constexpr uint32_t MaxTransfer = 4096;
constexpr uint32_t Readable = 1u;
constexpr uint32_t Writable = 2u;
constexpr uint32_t Disconnected = 4u;
constexpr uint32_t Acceptable = 8u;
constexpr int32_t ConnectionFailed = -111;
constexpr int32_t NoResources = -12;
constexpr int32_t NetworkUnavailable = -100;
constexpr int32_t NoNetworkAdapter = -19;
constexpr int32_t TimedOut = -110;

struct Status {
    uint32_t address;
    uint32_t netmask;
    uint32_t gateway;
    uint32_t link_up;
};
static_assert(sizeof(Status) == 16, "Network status ABI");

// Kernel-observed remote IPv4 endpoint, not HTTP-supplied identity.
struct Peer {
    uint32_t address;
    uint32_t port;
};
static_assert(sizeof(Peer) == 8, "Socket peer ABI");
#if defined(__x86_64__)
inline int32_t status(Status& out) {
    return invoke(Call::NetworkStatus, reinterpret_cast<uintptr_t>(&out), sizeof(out));
}

inline int32_t open() { return invoke(Call::SocketOpen); }
inline int32_t connect(uint32_t handle, uint32_t address, uint16_t port) {
    return invoke(Call::SocketConnect, handle, address, port);
}
inline int32_t events(uint32_t handle) {
    return invoke(Call::SocketEvents, handle);
}
inline int32_t read(uint32_t handle, void* buffer, uint32_t bytes) {
    return invoke(Call::SocketRead, handle, reinterpret_cast<uintptr_t>(buffer), bytes);
}
inline int32_t write(uint32_t handle, const void* buffer, uint32_t bytes) {
    return invoke(Call::SocketWrite, handle, reinterpret_cast<uintptr_t>(buffer), bytes);
}
// Listening requires authorization from the kernel service launcher.
inline int32_t listen(uint32_t handle, uint16_t port) {
    return invoke(Call::SocketListen, handle, port);
}
inline int32_t accept(uint32_t handle) {
    return invoke(Call::SocketAccept, handle);
}
inline int32_t peer(uint32_t handle, Peer& output) {
    return invoke(Call::SocketPeer, handle, reinterpret_cast<uintptr_t>(&output), sizeof(output));
}
// Graceful completion of a connected socket after queued data is acknowledged.
// WouldBlock retains ownership; success invalidates the handle immediately.
// On timeout or other failure, the caller must use close() to abort.
inline int32_t finish(uint32_t handle) {
    return invoke(Call::SocketFinish, handle);
}
inline int32_t close(uint32_t handle) {
    return invoke(Call::SocketClose, handle);
}
// Wait for requested readiness flags or a terminal connection event.
// Timeout is measured in kernel ticks; zero requests a nonblocking check.
inline int32_t wait(uint32_t handle, uint32_t mask, uint32_t timeout_ticks) {
    return invoke(Call::SocketWait, handle, mask, timeout_ticks);
}
#endif

}
#endif
