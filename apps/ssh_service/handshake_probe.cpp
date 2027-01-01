#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(204, "SSH Handshake Probe", Diagnostic, DiagnosticMode);
#include "handshake.h"
#include <yuanxiangos/network.h>
#include <new>

extern "C" {
void dropbear_ed25519_make_key(unsigned char*, unsigned char*);
void yuanxiangos_secure_zero(void*, size_t);
}

namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;
namespace S = YuanxiangOS::SSH;

namespace {
alignas(S::SocketStream) uint8_t stream_storage[sizeof(S::SocketStream)];
S::HandshakeWorkspace workspace;
S::HostIdentity identity;
uint8_t session_id[32];

void log(const char* text, uint32_t length) {
    U::write_log(text, length);
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    // Ephemeral host identity for isolated interoperability testing only.
    dropbear_ed25519_make_key(identity.public_key, identity.secret);
    const int32_t opened = N::open();
    if (opened <= 0) U::exit(180);
    const uint32_t listener = static_cast<uint32_t>(opened);
    if (N::listen(listener, 2222) != 0) U::exit(181);
    const char marker[] = "[SSH-PROBE] LISTEN 2222\r\n";
    log(marker, sizeof(marker) - 1);
    const int32_t event = N::wait(listener, N::Acceptable, 1500);
    if (event < 0 || !(event & N::Acceptable)) U::exit(182);
    const int32_t accepted = N::accept(listener);
    if (accepted <= 0) U::exit(183);
    const uint32_t handle = static_cast<uint32_t>(accepted);
    N::close(listener);
    auto* stream = new (stream_storage) S::SocketStream(handle);
    S::Transport transport;
    const uint32_t deadline = U::ticks() + 1000u;
    const bool established = S::handshake(*stream, transport, identity, workspace, session_id, deadline);
    yuanxiangos_secure_zero(&identity, sizeof(identity));
    uint32_t result = 184;
    if (established) {
        const char passed[] = "[SSH-PROBE] ENCRYPTED HANDSHAKE PASS\r\n";
        log(passed, sizeof(passed) - 1);
        S::View payload = {};
        if (stream->receive_packet(transport, payload, deadline)) {
            S::Reader request(payload);
            uint8_t type = 0;
            S::View service = {};
            if (request.byte(type) && type == 5 && request.string(service, 64) && request.done() && S::equal_text(service, "ssh-userauth")) {
                uint8_t response[128];
                S::Writer writer(response, sizeof(response));
                // No authentication is accepted by this test service.
                if (writer.byte(1) && writer.uint32(14) && writer.text("Authentication unavailable in handshake probe") && writer.text("") && stream->send_packet(transport, writer.result(), deadline)) {
                    const char rejected[] = "[SSH-PROBE] ENCRYPTED SERVICE REQUEST AUTH DENIED\r\n";
                    log(rejected, sizeof(rejected) - 1);
                    result = 0;
                    // Allow the TCP peer to receive the disconnect before abortive close.
                    const uint32_t until = U::ticks() + 100u;
                    while (static_cast<int32_t>(until - U::ticks()) > 0) U::yield();
                }
            }
        }
    }
    transport.fail();
    stream->clear();
    yuanxiangos_secure_zero(session_id, sizeof(session_id));
    N::close(handle);
    U::exit(result);
}
