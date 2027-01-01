#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(205, "SSH Login Probe", Diagnostic, DiagnosticMode);
#include "command_session.h"
#include "handshake.h"
#include "auth_session.h"
#include "login_fixture.h"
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
    const char marker[] = "[SSH-LOGIN] LISTEN 2222\r\n";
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
    const uint8_t username[] = "yuanxiangos";
    S::AuthorizedIdentity authorized = {};
    authorized.username = {username, sizeof(username) - 1};
    for (unsigned i = 0; i != 32; ++i) authorized.public_key[i] = login_public_key[i];
    uint32_t result = 184;
    if (established) {
        const char passed[] = "[SSH-LOGIN] ENCRYPTED HANDSHAKE PASS\r\n";
        log(passed, sizeof(passed) - 1);
        if (S::authenticate_session(*stream, transport, {session_id, sizeof(session_id)}, authorized, U::ticks() + 1000u)) {
            const char authenticated[] = "[SSH-LOGIN] PUBLICKEY AUTHENTICATED\r\n";
            log(authenticated, sizeof(authenticated) - 1);
            if (S::command_session(*stream, transport, U::ticks() + 1000u)) {
                const char completed[] = "[SSH-LOGIN] COMMAND SESSION PASS\r\n";
                log(completed, sizeof(completed) - 1);
                result = 0;
                const uint32_t until = U::ticks() + 50u;
                while (static_cast<int32_t>(until - U::ticks()) > 0) U::yield();
            } else {
                result = 186;
            }
        } else {
            const char rejected[] = "[SSH-LOGIN] AUTHENTICATION REJECTED\r\n";
            log(rejected, sizeof(rejected) - 1);
            result = 185;
        }
    }
    transport.fail();
    stream->clear();
    yuanxiangos_secure_zero(session_id, sizeof(session_id));
    N::close(handle);
    U::exit(result);
}
