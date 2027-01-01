#include "authentication.h"

extern "C" {
#include "curve25519.h"
void yuanxiangos_secure_zero(void*, size_t);
}

namespace YuanxiangOS::SSH {
namespace {
constexpr uint32_t MaxAuthRequest = 1024;

AuthResult reject(Writer& response) {
    if (!response.byte(51) || !response.text("publickey") || !response.boolean(false)) return AuthResult::Malformed;
    return AuthResult::Rejected;
}

bool key_matches(View key, const AuthorizedIdentity& authorized) {
    if (!key.data || key.size != 32) return false;
    uint8_t difference = 0, nonzero = 0;
    for (unsigned i = 0; i != 32; ++i) {
        difference |= key.data[i] ^ authorized.public_key[i];
        nonzero |= authorized.public_key[i];
    }
    return difference == 0 && nonzero != 0;
}

// Ed25519 signatures require canonical S < group order L.
bool canonical_signature(View signature) {
    if (!signature.data || signature.size != 64) return false;
    constexpr uint8_t order[32] = {
        0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,
        0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x10
    };
    for (int i = 31; i >= 0; --i) {
        if (signature.data[32 + i] < order[i]) return true;
        if (signature.data[32 + i] > order[i]) return false;
    }
    return false;
}
}

AuthResult authenticate_public_key(View request, View session_id,
                                  const AuthorizedIdentity& authorized,
                                  Writer& response) {
    if (!request.data || request.size > MaxAuthRequest ||
        !session_id.data || session_id.size != 32 ||
        !authorized.username.data || !authorized.username.size ||
        authorized.username.size > 64) return AuthResult::Malformed;

    Reader reader(request);
    uint8_t type = 0;
    View username = {}, service = {}, method = {};
    if (!reader.byte(type) || type != 50 ||
        !reader.string(username, 64) ||
        !reader.string(service, 64) ||
        !reader.string(method, 64)) return AuthResult::Malformed;

    if (!equal_text(service, "ssh-connection")) return reject(response);
    if (equal_text(method, "none")) {
        if (!reader.done()) return AuthResult::Malformed;
        return reject(response);
    }
    if (!equal_text(method, "publickey")) return reject(response);

    uint8_t signed_request = 0;
    View algorithm = {}, blob = {};
    if (!reader.byte(signed_request) || signed_request > 1 ||
        !reader.string(algorithm, 64) || !reader.string(blob, 256)) return AuthResult::Malformed;
    const uint32_t signed_length = request.size - reader.remaining();
    View signature_blob = {};
    if (signed_request && !reader.string(signature_blob, 256)) return AuthResult::Malformed;
    if (!reader.done()) return AuthResult::Malformed;

    if (!equal(username, authorized.username) || !equal_text(algorithm, "ssh-ed25519")) return reject(response);
    Reader key_reader(blob);
    View key_algorithm = {}, public_key = {};
    if (!key_reader.string(key_algorithm, 64) || !key_reader.string(public_key, 32) ||
        !key_reader.done()) return AuthResult::Malformed;
    if (!equal_text(key_algorithm, "ssh-ed25519") || !key_matches(public_key, authorized)) return reject(response);

    if (!signed_request) {
        if (!response.byte(60) || !response.string(algorithm) || !response.string(blob)) return AuthResult::Malformed;
        return AuthResult::PublicKeyAccepted;
    }

    Reader signature_reader(signature_blob);
    View signature_algorithm = {}, signature = {};
    if (!signature_reader.string(signature_algorithm, 64) ||
        !signature_reader.string(signature, 64) || !signature_reader.done()) return AuthResult::Malformed;
    if (!equal_text(signature_algorithm, "ssh-ed25519") || !canonical_signature(signature)) return reject(response);

    // RFC 4252: string(session identifier) followed by the exact original
    // USERAUTH_REQUEST fields, excluding the signature field itself.
    uint8_t signed_data[MaxAuthRequest + 36] = {};
    Writer signed_writer(signed_data, sizeof(signed_data));
    if (!signed_writer.string(session_id) || !signed_writer.bytes({request.data, signed_length})) return AuthResult::Malformed;
    const View data = signed_writer.result();
    const bool valid = dropbear_ed25519_verify(data.data, data.size, signature.data, signature.size, authorized.public_key) == 0;
    yuanxiangos_secure_zero(signed_data, sizeof(signed_data));
    if (!valid) return reject(response);
    if (!response.byte(52)) return AuthResult::Malformed;
    return AuthResult::Authenticated;
}

}
