#include "server_exchange.h"

extern "C" {
#include "curve25519.h"
void yuanxiangos_secure_zero(void*, size_t);
}

namespace YuanxiangOS::SSH {
namespace {
struct TemporarySecrets {
    uint8_t ephemeral[32] = {};
    uint8_t shared[32] = {};
    uint8_t hash[32] = {};
    ~TemporarySecrets() { yuanxiangos_secure_zero(this, sizeof(*this)); }
};
}

bool server_exchange(const ExchangeTranscript& transcript,
                     const HostIdentity& identity, RandomFill random,
                     uint8_t* output, uint32_t capacity, uint32_t& written,
                     uint8_t (&session_id)[32], SessionKeys& keys) {
    written = 0;
    yuanxiangos_secure_zero(session_id, sizeof(session_id));
    yuanxiangos_secure_zero(&keys, sizeof(keys));
    if (!random || !output || capacity < 179 ||
        !transcript.client_public.data || transcript.client_public.size != 32) return false;

    TemporarySecrets temp;
    if (!random(temp.ephemeral, sizeof(temp.ephemeral))) return false;
    const uint8_t basepoint[32] = {9};
    uint8_t server_public[32] = {};
    dropbear_curve25519_scalarmult(server_public, temp.ephemeral, basepoint);
    dropbear_curve25519_scalarmult(temp.shared, temp.ephemeral, transcript.client_public.data);

    uint8_t host_blob[64] = {};
    Writer host_writer(host_blob, sizeof(host_blob));
    if (!host_writer.text("ssh-ed25519") ||
        !host_writer.string({identity.public_key, 32})) return false;

    ExchangeTranscript complete = transcript;
    complete.host_key_blob = host_writer.result();
    complete.server_public = {server_public, sizeof(server_public)};
    if (!exchange_hash(complete, {temp.shared, sizeof(temp.shared)}, temp.hash)) return false;

    uint8_t signature[64] = {};
    unsigned long signature_length = sizeof(signature);
    dropbear_ed25519_sign(temp.hash, sizeof(temp.hash), signature, &signature_length,
                         identity.secret, identity.public_key);
    // Reject an inconsistent provisioned host key pair.
    if (signature_length != 64 ||
        dropbear_ed25519_verify(temp.hash, sizeof(temp.hash), signature, 64, identity.public_key) != 0) return false;

    uint8_t signature_blob[96] = {};
    Writer signature_writer(signature_blob, sizeof(signature_blob));
    if (!signature_writer.text("ssh-ed25519") ||
        !signature_writer.string({signature, 64})) return false;

    Writer reply(output, capacity);
    if (!reply.byte(31) || !reply.string(host_writer.result()) ||
        !reply.string({server_public, sizeof(server_public)}) ||
        !reply.string(signature_writer.result())) return false;

    if (!derive_session_keys({temp.shared, sizeof(temp.shared)},
                             {temp.hash, sizeof(temp.hash)},
                             {temp.hash, sizeof(temp.hash)}, keys)) return false;
    for (unsigned i = 0; i != sizeof(session_id); ++i) session_id[i] = temp.hash[i];
    written = reply.result().size;
    return true;
}

}

namespace YuanxiangOS::SSH {
bool validate_host_identity(const HostIdentity& identity) {
    uint8_t secret_bits = 0, public_bits = 0;
    for (unsigned i = 0; i != 32; ++i) {
        secret_bits |= identity.secret[i];
        public_bits |= identity.public_key[i];
    }
    if (!secret_bits || !public_bits) return false;
    const uint8_t challenge[] = "YuanxiangOS SSH host identity validation v1";
    uint8_t signature[64] = {};
    unsigned long length = sizeof(signature);
    dropbear_ed25519_sign(challenge, sizeof(challenge) - 1, signature, &length, identity.secret, identity.public_key);
    const bool valid = length == sizeof(signature) && dropbear_ed25519_verify(challenge, sizeof(challenge) - 1, signature, sizeof(signature), identity.public_key) == 0;
    yuanxiangos_secure_zero(signature, sizeof(signature));
    return valid;
}
}
