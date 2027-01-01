#include "server_exchange.h"
#include "exchange_vectors.h"

namespace S = YuanxiangOS::SSH;
namespace {
template <size_t N> S::View view(const uint8_t (&data)[N]) {
    return {data, static_cast<uint32_t>(N)};
}
bool fixture_random(uint8_t* output, uint32_t length) {
    if (length != sizeof(ex_ephemeral)) return false;
    for (uint32_t i = 0; i != length; ++i) output[i] = ex_ephemeral[i];
    return true;
}
bool failed_random(uint8_t*, uint32_t) { return false; }
bool zeroed(S::View value) {
    uint8_t bits = 0;
    for (uint32_t i = 0; i != value.size; ++i) bits |= value.data[i];
    return bits == 0;
}
}

extern "C" int yuanxiangos_ssh_server_exchange_self_test() {
    S::ExchangeTranscript transcript = {};
    transcript.client_identification = view(ex_vc);
    transcript.server_identification = view(ex_vs);
    transcript.client_kexinit = view(ex_ic);
    transcript.server_kexinit = view(ex_is);
    transcript.client_public = view(ex_qc);
    S::HostIdentity identity = {};
    for (unsigned i = 0; i != 32; ++i) {
        identity.secret[i] = ex_host_seed[i];
        identity.public_key[i] = ex_host_public[i];
    }
    if (!S::validate_host_identity(identity)) return 171;
    S::HostIdentity invalid_identity = identity;
    invalid_identity.secret[0] ^= 1;
    if (S::validate_host_identity(invalid_identity)) return 172;
    invalid_identity = identity;
    invalid_identity.public_key[0] ^= 1;
    if (S::validate_host_identity(invalid_identity)) return 173;
    invalid_identity = {};
    if (S::validate_host_identity(invalid_identity)) return 174;
    uint8_t reply[256] = {}, session[32] = {};
    S::SessionKeys keys = {};
    uint32_t written = 0;
    if (!S::server_exchange(transcript, identity, fixture_random, reply, sizeof(reply), written, session, keys)) return 160;
    if (!S::equal({reply, written}, view(ex_reply))) return 161;
    if (!S::equal(view(session), view(ex_hash))) return 162;
    if (!S::equal(view(keys.client_to_server), view(ex_c2s))) return 163;
    if (!S::equal(view(keys.server_to_client), view(ex_s2c))) return 164;
    if (S::server_exchange(transcript, identity, failed_random, reply, sizeof(reply), written, session, keys)) return 165;
    if (written || !zeroed(view(session)) || !zeroed(view(keys.client_to_server)) || !zeroed(view(keys.server_to_client))) return 166;
    uint8_t invalid_public[32] = {};
    transcript.client_public = view(invalid_public);
    if (S::server_exchange(transcript, identity, fixture_random, reply, sizeof(reply), written, session, keys)) return 167;
    transcript.client_public = view(ex_qc);
    identity.secret[0] ^= 1;
    if (S::server_exchange(transcript, identity, fixture_random, reply, sizeof(reply), written, session, keys)) return 168;
    identity.secret[0] ^= 1;
    if (S::server_exchange(transcript, identity, fixture_random, reply, 64, written, session, keys)) return 169;
    if (written || !zeroed(view(session)) || !zeroed(view(keys.client_to_server)) || !zeroed(view(keys.server_to_client))) return 170;
    return 0;
}
