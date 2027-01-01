#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(206, "SSH Multi Session Probe", Diagnostic, DiagnosticMode);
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
    // Experimental service: retain one host identity across connections.
    dropbear_ed25519_make_key(identity.public_key, identity.secret);
    const uint8_t username[] = "yuanxiangos";
    S::AuthorizedIdentity authorized = {};
    authorized.username = {username, sizeof(username) - 1};
    for (unsigned i = 0; i != 32; ++i) authorized.public_key[i] = login_public_key[i];
    const int32_t opened = N::open();
    if (opened <= 0) U::exit(180);
    const uint32_t listener = static_cast<uint32_t>(opened);
    if (N::listen(listener, 2222) != 0) {
        N::close(listener);
        U::exit(181);
    }
    const char marker[] = "[SSH-MULTI] LISTEN 2222\r\n";
    log(marker, sizeof(marker) - 1);
    unsigned completed = 0;
    unsigned rejected = 0;
    // Bounded development fixture: valid, invalid, valid connections.
    for (unsigned attempt = 0; attempt != 3; ++attempt) {
        const uint32_t accept_start = U::ticks();
        int32_t accepted = -1;
        while (uint32_t(U::ticks() - accept_start) < 2000u) {
            const int32_t event = N::wait(listener, N::Acceptable, 100);
            if (event < 0) break;
            if (!(event & N::Acceptable)) continue;
            accepted = N::accept(listener);
            if (accepted > 0) break;
            U::yield();
        }
        if (accepted <= 0) break;
        const uint32_t handle = static_cast<uint32_t>(accepted);
        auto* stream = new (stream_storage) S::SocketStream(handle);
        {
            S::Transport transport;
            const bool established = S::handshake(*stream, transport, identity, workspace, session_id, U::ticks() + 1000u);
            if (established) {
                if (S::authenticate_session(*stream, transport, {session_id, sizeof(session_id)}, authorized, U::ticks() + 1000u)) {
                    if (S::command_session(*stream, transport, U::ticks() + 1000u)) {
                        ++completed;
                        const char message[] = "[SSH-MULTI] COMMAND COMPLETE\r\n";
                        log(message, sizeof(message) - 1);
                        const uint32_t until = U::ticks() + 50u;
                        while (static_cast<int32_t>(until - U::ticks()) > 0) U::yield();
                    }
                } else {
                    ++rejected;
                    const char message[] = "[SSH-MULTI] AUTHENTICATION REJECTED\r\n";
                    log(message, sizeof(message) - 1);
                }
            }
            transport.fail();
        }
        stream->clear();
        stream->~SocketStream();
        yuanxiangos_secure_zero(session_id, sizeof(session_id));
        yuanxiangos_secure_zero(&workspace, sizeof(workspace));
        N::close(handle);
    }
    N::close(listener);
    yuanxiangos_secure_zero(&identity, sizeof(identity));
    if (completed == 2 && rejected == 1) {
        const char passed[] = "[SSH-MULTI] REPEATED SESSION PASS\r\n";
        log(passed, sizeof(passed) - 1);
        U::exit(0);
    }
    U::exit(201);
}
