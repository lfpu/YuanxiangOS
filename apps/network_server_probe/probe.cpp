#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(202, "Network Server Probe", Diagnostic, DiagnosticMode);
#include <yuanxiangos/network.h>

namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;

static void log(const char* text, uint32_t length) {
    U::write_log(text, length);
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    N::Status status = {};
    if (N::status(status) != 0 || status.address != 0xc000020fu || !status.link_up) U::exit(1);
    const int32_t opened = N::open();
    if (opened <= 0) U::exit(2);
    const uint32_t listener = static_cast<uint32_t>(opened);
    if (N::listen(listener, 22) != U::PermissionDenied) U::exit(31);
    if (N::listen(listener, 18081) != U::PermissionDenied) U::exit(32);
    if (N::listen(listener, 18082) != 0) U::exit(3);
    N::Peer peer{};
    if (N::peer(listener, peer) != N::ConnectionFailed) U::exit(33);
    if (N::accept(listener) != U::WouldBlock) U::exit(4);
    const char marker[] = "[NET-SERVER-PROBE] LISTEN 18082\r\n";
    log(marker, sizeof(marker) - 1);
    const int32_t ready = N::wait(listener, N::Acceptable, 1000);
    if (ready < 0 || !(ready & N::Acceptable)) U::exit(5);
    const int32_t accepted = N::accept(listener);
    if (accepted <= 0 || accepted == opened) U::exit(6);
    const uint32_t session = static_cast<uint32_t>(accepted);
    if (N::peer(session, peer) != 0 || !peer.address || !peer.port || peer.port > 65535u) U::exit(34);
    if (U::invoke(U::Call::SocketPeer, session, 0, sizeof(peer)) != U::BadAddress) U::exit(35);
    if (U::invoke(U::Call::SocketPeer, session, reinterpret_cast<uintptr_t>(&peer), 0) != U::InvalidArgument) U::exit(36);
    if (N::close(listener) != 0) U::exit(7);
    if (N::events(listener) != U::PermissionDenied) U::exit(8);
    const char payload[] = "YuanxiangOS inbound Ring3 test";
    constexpr uint32_t length = sizeof(payload) - 1;
    uint8_t buffer[length] = {};
    uint32_t received = 0;
    while (received < length) {
        const int32_t event = N::wait(session, N::Readable, 500);
        if (event < 0 || !(event & N::Readable)) U::exit(9);
        const int32_t count = N::read(session, buffer + received, length - received);
        if (count <= 0 || static_cast<uint32_t>(count) > length - received) U::exit(10);
        received += static_cast<uint32_t>(count);
    }
    for (uint32_t i = 0; i != length; ++i) {
        if (buffer[i] != static_cast<uint8_t>(payload[i])) U::exit(11);
    }
    uint32_t sent = 0;
    while (sent < length) {
        const int32_t event = N::wait(session, N::Writable, 500);
        if (event < 0 || !(event & N::Writable)) U::exit(12);
        const int32_t count = N::write(session, buffer + sent, length - sent);
        if (count == U::WouldBlock) continue;
        if (count <= 0 || static_cast<uint32_t>(count) > length - sent) U::exit(13);
        sent += static_cast<uint32_t>(count);
    }
    // Wait for the peer to acknowledge the echo and finish its send side.
    const int32_t disconnected = N::wait(session, N::Disconnected, 500);
    if (disconnected < 0 || !(disconnected & N::Disconnected)) U::exit(14);
    if (N::read(session, buffer, sizeof(buffer)) != 0) U::exit(15);
    if (N::close(session) != 0) U::exit(16);
    if (N::peer(session, peer) != U::PermissionDenied) U::exit(37);
    const char peer_passed[] = "[NET-SERVER-PROBE] SOCKET PEER ABI PASS\r\n";
    log(peer_passed, sizeof(peer_passed) - 1);
    const char passed[] = "[NET-SERVER-PROBE] CPL3 LISTEN ACCEPT ECHO PASS\r\n";
    log(passed, sizeof(passed) - 1);
    U::exit(0);
}
