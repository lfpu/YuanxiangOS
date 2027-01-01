#include "auth_session.h"

namespace YuanxiangOS::SSH {
namespace {
constexpr unsigned MaxRequests = 16;
constexpr unsigned MaxFailures = 5;

bool authenticate(SocketStream& stream, Transport& transport, View session_id,
                  const AuthorizedIdentity& identity, uint32_t deadline) {
    if (!transport.established() || !session_id.data || session_id.size != 32) return false;
    if (!identity.username.data || !identity.username.size || identity.username.size > 64) return false;
    uint8_t nonzero = 0;
    for (uint8_t value : identity.public_key) nonzero |= value;
    if (!nonzero) return false;

    View message = {};
    if (!stream.receive_packet(transport, message, deadline)) return false;
    Reader service(message);
    uint8_t type = 0;
    View name = {};
    if (!service.byte(type) || type != 5 || !service.string(name, 64) ||
        !service.done() || !equal_text(name, "ssh-userauth")) return false;

    uint8_t response[512] = {};
    Writer accepted(response, sizeof(response));
    if (!accepted.byte(6) || !accepted.text("ssh-userauth") ||
        !stream.send_packet(transport, accepted.result(), deadline)) return false;

    unsigned failures = 0;
    for (unsigned attempt = 0; attempt != MaxRequests; ++attempt) {
        if (!stream.receive_packet(transport, message, deadline)) return false;
        Writer writer(response, sizeof(response));
        const AuthResult result = authenticate_public_key(message, session_id, identity, writer);
        if (result == AuthResult::Malformed || !writer.valid() || !writer.result().size) return false;
        if (!stream.send_packet(transport, writer.result(), deadline)) return false;
        if (result == AuthResult::Authenticated) return true;
        if (result == AuthResult::Rejected && ++failures >= MaxFailures) return false;
        // PublicKeyAccepted is only an unsigned key query. Never open a channel.
    }
    return false;
}
}

bool authenticate_session(SocketStream& stream, Transport& transport,
                          View session_id, const AuthorizedIdentity& identity,
                          uint32_t deadline) {
    if (authenticate(stream, transport, session_id, identity, deadline)) return true;
    transport.fail();
    stream.clear();
    return false;
}

}
