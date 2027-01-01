#include "key_exchange.h"
#include "kex_vectors.h"

namespace S = YuanxiangOS::SSH;
namespace {
template <size_t N> S::View view(const uint8_t (&data)[N]) {
    return {data, static_cast<uint32_t>(N)};
}
bool zeroed(S::View data) {
    uint8_t value = 0;
    for (uint32_t i = 0; i != data.size; ++i) value |= data.data[i];
    return value == 0;
}
}

extern "C" int yuanxiangos_ssh_key_exchange_self_test() {
    const S::ExchangeTranscript transcript = {view(vc), view(vs), view(ic), view(iss), view(host), view(qc), view(qs)};
    uint8_t hash[32] = {};
    S::SessionKeys keys = {};
    if (!S::exchange_hash(transcript, view(secret), hash)) return 61;
    if (!S::equal(view(hash), view(exchange))) return 62;
    if (!S::derive_session_keys(view(secret), view(hash), view(hash), keys)) return 63;
    if (!S::equal(view(keys.client_to_server), view(c2s))) return 64;
    if (!S::equal(view(keys.server_to_client), view(s2c))) return 65;
    if (!S::derive_session_keys(view(secret), view(hash), view(prior_session), keys)) return 66;
    if (!S::equal(view(keys.client_to_server), view(rekey_c2s))) return 67;
    if (!S::equal(view(keys.server_to_client), view(rekey_s2c))) return 68;
    uint8_t invalid[32] = {};
    if (S::derive_session_keys(view(invalid), view(hash), view(hash), keys)) return 69;
    if (!zeroed(view(keys.client_to_server)) || !zeroed(view(keys.server_to_client))) return 70;
    if (S::exchange_hash(transcript, view(invalid), hash) || !zeroed(view(hash))) return 71;
    if (S::exchange_hash(transcript, {secret, 31}, hash)) return 72;
    auto malformed = transcript;
    malformed.client_public.size = 31;
    if (S::exchange_hash(malformed, view(secret), hash)) return 73;
    return 0;
}
