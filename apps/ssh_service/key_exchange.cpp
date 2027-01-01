#include "key_exchange.h"

extern "C" {
#include "tomcrypt.h"
void yuanxiangos_secure_zero(void*, size_t);
}

namespace YuanxiangOS::SSH {
namespace {

bool update(hash_state& state, View data) {
    if (!data.size) return true;
    return data.data && sha256_process(&state, data.data, data.size) == CRYPT_OK;
}

bool update_string(hash_state& state, View data, uint32_t limit) {
    if (data.size > limit || (data.size && !data.data)) return false;
    uint8_t length[4];
    Writer writer(length, sizeof(length));
    return writer.uint32(data.size) && update(state, writer.result()) && update(state, data);
}

bool encode_secret(View secret, uint8_t (&encoded)[37], View& result) {
    result = {};
    if (!secret.data || secret.size != 32) return false;
    uint8_t nonzero = 0;
    for (uint32_t i = 0; i != secret.size; ++i) nonzero |= secret.data[i];
    if (!nonzero) return false;
    Writer writer(encoded, sizeof(encoded));
    if (!writer.positive_mpint(secret)) return false;
    result = writer.result();
    return true;
}

bool derive(View encoded_secret, View hash, View session, uint8_t letter, uint8_t* output) {
    hash_state state;
    bool ok = sha256_init(&state) == CRYPT_OK &&
              update(state, encoded_secret) && update(state, hash) &&
              update(state, {&letter, 1}) && update(state, session) &&
              sha256_done(&state, output) == CRYPT_OK;
    if (ok) {
        ok = sha256_init(&state) == CRYPT_OK &&
             update(state, encoded_secret) && update(state, hash) &&
             update(state, {output, 32}) && sha256_done(&state, output + 32) == CRYPT_OK;
    }
    yuanxiangos_secure_zero(&state, sizeof(state));
    return ok;
}
}

bool exchange_hash(const ExchangeTranscript& t, View shared_secret, uint8_t (&hash)[32]) {
    yuanxiangos_secure_zero(hash, sizeof(hash));
    if (!valid_identification(t.client_identification) || !valid_identification(t.server_identification) ||
        t.client_public.size != 32 || t.server_public.size != 32 ||
        !t.host_key_blob.size || !t.client_kexinit.size || !t.server_kexinit.size) return false;
    uint8_t encoded[37] = {};
    View secret = {};
    if (!encode_secret(shared_secret, encoded, secret)) return false;
    hash_state state;
    const bool ok = sha256_init(&state) == CRYPT_OK &&
        update_string(state, t.client_identification, MaxIdentificationBytes) &&
        update_string(state, t.server_identification, MaxIdentificationBytes) &&
        update_string(state, t.client_kexinit, MaxPacketBytes) &&
        update_string(state, t.server_kexinit, MaxPacketBytes) &&
        update_string(state, t.host_key_blob, 1024) &&
        update_string(state, t.client_public, 32) &&
        update_string(state, t.server_public, 32) &&
        update(state, secret) && sha256_done(&state, hash) == CRYPT_OK;
    yuanxiangos_secure_zero(encoded, sizeof(encoded));
    yuanxiangos_secure_zero(&state, sizeof(state));
    if (!ok) yuanxiangos_secure_zero(hash, sizeof(hash));
    return ok;
}

bool derive_session_keys(View shared_secret, View hash, View session_id, SessionKeys& keys) {
    yuanxiangos_secure_zero(&keys, sizeof(keys));
    if (!hash.data || hash.size != 32 || !session_id.data || session_id.size != 32) return false;
    uint8_t encoded[37] = {};
    View secret = {};
    if (!encode_secret(shared_secret, encoded, secret)) return false;
    const bool ok = derive(secret, hash, session_id, 'C', keys.client_to_server) &&
                    derive(secret, hash, session_id, 'D', keys.server_to_client);
    yuanxiangos_secure_zero(encoded, sizeof(encoded));
    if (!ok) yuanxiangos_secure_zero(&keys, sizeof(keys));
    return ok;
}

}
