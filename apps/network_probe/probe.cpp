#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(201, "Network Probe", Diagnostic, DiagnosticMode);
#include <yuanxiangos/network.h>
#include <yuanxiangos/random.h>

namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;

static void log(const char* text, uint32_t length) {
    uint32_t sent = 0;
    while (sent < length) {
        const int32_t n = U::write_log(text + sent, length - sent);
        if (n <= 0 || static_cast<uint32_t>(n) > length - sent) U::exit(90);
        sent += static_cast<uint32_t>(n);
    }
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    uint8_t random_a[256] = {};
    uint8_t random_b[256] = {};
    if (U::get_random(random_a, sizeof(random_a)) != sizeof(random_a)) U::exit(24);
    if (U::get_random(random_b, sizeof(random_b)) != sizeof(random_b)) U::exit(25);
    uint8_t difference = 0, nonzero = 0;
    for (unsigned i = 0; i != sizeof(random_a); ++i) {
        difference |= random_a[i] ^ random_b[i];
        nonzero |= random_a[i];
    }
    if (!difference || !nonzero) U::exit(26);
    if (U::get_random(random_a, 0) != U::InvalidArgument) U::exit(27);
    if (U::get_random(random_a, 257) != U::InvalidArgument) U::exit(28);
    if (U::get_random(nullptr, 32) != U::BadAddress) U::exit(29);
    volatile uint8_t* clear_a = random_a;
    volatile uint8_t* clear_b = random_b;
    for (unsigned i = 0; i != sizeof(random_a); ++i) {
        clear_a[i] = 0;
        clear_b[i] = 0;
    }
    const char rng_marker[] = "[NET-PROBE] RNG SYSCALL PASS\r\n";
    log(rng_marker, sizeof(rng_marker) - 1);
    N::Status status = {};
    if (N::status(status) != 0 || status.address != 0xc000020fu || !status.link_up) U::exit(1);
    if (U::invoke(U::Call::NetworkStatus, 0, sizeof(status)) != U::BadAddress) U::exit(2);
    if (U::invoke(U::Call::NetworkStatus, reinterpret_cast<uintptr_t>(&status), 1) != U::InvalidArgument) U::exit(3);
    const int32_t opened = N::open();
    if (opened <= 0) U::exit(4);
    const uint32_t handle = static_cast<uint32_t>(opened);
    N::Peer peer{};
    if (N::peer(handle, peer) != N::ConnectionFailed) U::exit(30);
    if (N::peer(0x7fffffffu, peer) != U::PermissionDenied) U::exit(31);
    if (N::events(handle) != 0) U::exit(5);
    // An ordinary application must not acquire server-listening privileges.
    if (N::listen(handle, 18082) != U::PermissionDenied) U::exit(22);
    if (N::accept(handle) != U::PermissionDenied) U::exit(23);
    if (N::wait(handle, N::Readable, 0) != 0) U::exit(6);
    const uint32_t before = U::ticks();
    if (N::wait(handle, N::Readable, 20) != N::TimedOut) U::exit(7);
    if (U::ticks() - before < 20u) U::exit(8);
    if (N::wait(handle, 0, 10) != U::InvalidArgument) U::exit(9);
    if (N::connect(handle, 0xc0000202u, 18081) != U::WouldBlock) U::exit(10);
    const int32_t ready = N::wait(handle, N::Writable, 500);
    if (ready < 0 || !(ready & N::Writable) || (ready & N::Disconnected)) U::exit(11);
    if (N::peer(handle, peer) != 0 || peer.address != 0xc0000202u || peer.port != 18081u) U::exit(32);
    if (U::invoke(U::Call::SocketPeer, handle, 0, sizeof(peer)) != U::BadAddress) U::exit(33);
    if (U::invoke(U::Call::SocketPeer, handle, reinterpret_cast<uintptr_t>(&peer), sizeof(peer) - 1) != U::InvalidArgument) U::exit(34);
    if (U::invoke(U::Call::SocketPeer, handle, reinterpret_cast<uintptr_t>(&peer), sizeof(peer), 1) != U::InvalidArgument) U::exit(35);
    const char payload[] = "YuanxiangOS Ring3 network probe";
    const uint32_t length = sizeof(payload) - 1;
    if (U::invoke(U::Call::SocketWrite, handle, 0, length) != U::BadAddress) U::exit(12);
    if (N::write(handle, payload, length) != static_cast<int32_t>(length)) U::exit(13);
    uint8_t response[sizeof(payload)] = {};
    uint32_t received = 0;
    while (received < length) {
        const int32_t readable = N::wait(handle, N::Readable, 500);
        if (readable < 0 || !(readable & N::Readable)) U::exit(14);
        // A failed user-memory copy must not consume the pending payload.
        if (U::invoke(U::Call::SocketRead, handle, 0, length - received) != U::BadAddress) U::exit(15);
        const int32_t count = N::read(handle, response + received, length - received);
        if (count <= 0 || static_cast<uint32_t>(count) > length - received) U::exit(16);
        received += static_cast<uint32_t>(count);
    }
    for (uint32_t i = 0; i != length; ++i) {
        if (response[i] != static_cast<uint8_t>(payload[i])) U::exit(17);
    }
    if (N::close(handle) != 0) U::exit(18);
    if (N::events(handle) != U::PermissionDenied) U::exit(19);
    if (N::peer(handle, peer) != U::PermissionDenied) U::exit(36);
    const int32_t next = N::open();
    if (next <= 0 || next == opened) U::exit(20);
    if (N::close(static_cast<uint32_t>(next)) != 0) U::exit(21);
    const char peer_passed[] = "[NET-PROBE] SOCKET PEER ABI PASS\r\n";
    log(peer_passed, sizeof(peer_passed) - 1);
    const char marker[] = "[NET-PROBE] CPL3 SOCKET WAIT COPY STALE HANDLE PASS\r\n";
    log(marker, sizeof(marker) - 1);
    U::exit(0);
}
