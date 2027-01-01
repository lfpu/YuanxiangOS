#include <yuanxiangos/system_brand.h>
#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(101, "SSH Service", Service, ServiceMode);
#include "shell_input.h"
#include "command_session.h"
#include "handshake.h"
#include "auth_session.h"
#include <yuanxiangos/ssh.h>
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
    namespace C = YuanxiangOS::UserABI::SSH;
    C::Configuration config = {};
    if (C::get_configuration(config) != 0) U::exit(220);
    if (config.version != C::ConfigurationVersion || !config.port || config.port > 65535u) {
        yuanxiangos_secure_zero(&config, sizeof(config));
        U::exit(221);
    }
    const uint16_t port = static_cast<uint16_t>(config.port);
    const uint8_t username[] = YUANXIANGOS_PRODUCT_SSH_USERNAME;
    S::AuthorizedIdentity authorized = {};
    authorized.username = {username, sizeof(username) - 1};
    for (unsigned i = 0; i != 32; ++i) {
        authorized.public_key[i] = config.authorized_key[i];
        identity.secret[i] = config.host_seed[i];
        identity.public_key[i] = config.host_public[i];
    }
    yuanxiangos_secure_zero(&config, sizeof(config));
    uint8_t authorized_bits = 0;
    for (uint8_t value : authorized.public_key) authorized_bits |= value;
    if (!authorized_bits || !S::validate_host_identity(identity)) {
        yuanxiangos_secure_zero(&identity, sizeof(identity));
        yuanxiangos_secure_zero(&authorized, sizeof(authorized));
        U::exit(225);
    }
    if (!S::shell_input_self_test()) {
        yuanxiangos_secure_zero(&identity, sizeof(identity));
        yuanxiangos_secure_zero(&authorized, sizeof(authorized));
        U::exit(226);
    }
    const char input_marker[] = "[SSH-SHELL] INPUT SELF TEST PASS\r\n";
    log(input_marker, sizeof(input_marker) - 1);
    const int32_t opened = N::open();
    if (opened <= 0) {
        yuanxiangos_secure_zero(&identity, sizeof(identity));
        U::exit(222);
    }
    const uint32_t listener = static_cast<uint32_t>(opened);
    if (N::listen(listener, port) != 0) {
        N::close(listener);
        yuanxiangos_secure_zero(&identity, sizeof(identity));
        U::exit(223);
    }
    const char marker[] = "[SSH-SERVICE] LISTENING\r\n";
    log(marker, sizeof(marker) - 1);
    for (;;) {
        const int32_t event = N::wait(listener, N::Acceptable, 100);
        if (event == U::WouldBlock || event == N::TimedOut) continue;
        if (event < 0) {
            yuanxiangos_secure_zero(&identity, sizeof(identity));
            yuanxiangos_secure_zero(&authorized, sizeof(authorized));
            const char error[] = "[SSH-SERVICE] LISTENER WAIT FAILED\r\n";
            log(error, sizeof(error) - 1);
            break;
        }
        if (event & N::Disconnected) break;
        if (!(event & N::Acceptable)) continue;
        const int32_t accepted = N::accept(listener);
        if (accepted <= 0) { U::yield(); continue; }
        const uint32_t handle = static_cast<uint32_t>(accepted);
        auto* stream = new (stream_storage) S::SocketStream(handle);
        {
            S::Transport transport;
            if (S::handshake(*stream, transport, identity, workspace, session_id, U::ticks() + 1000u)) {
                if (S::authenticate_session(*stream, transport, {session_id, sizeof(session_id)}, authorized, U::ticks() + 1000u)) {
                    if (S::command_session(*stream, transport, U::ticks() + 1000u)) {
                        const char message[] = "[SSH-SERVICE] SESSION COMPLETE\r\n";
                        log(message, sizeof(message) - 1);
                        const uint32_t until = U::ticks() + 50u;
                        while (static_cast<int32_t>(until - U::ticks()) > 0) U::yield();
                    }
                }
            }
            transport.fail();
        }
        stream->clear();
        stream->~SocketStream();
        yuanxiangos_secure_zero(session_id, sizeof(session_id));
        yuanxiangos_secure_zero(&workspace, sizeof(workspace));
        N::close(handle);
        U::yield();
    }
    N::close(listener);
    yuanxiangos_secure_zero(&identity, sizeof(identity));
    yuanxiangos_secure_zero(&authorized, sizeof(authorized));
    U::exit(224);
}
