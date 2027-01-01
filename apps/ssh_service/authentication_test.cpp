#include "authentication.h"
#include "auth_vectors.h"

namespace S = YuanxiangOS::SSH;
namespace {
template <size_t N> S::View view(const uint8_t (&data)[N]) {
    return {data, static_cast<uint32_t>(N)};
}
}

extern "C" int yuanxiangos_ssh_authentication_self_test() {
    const uint8_t username[] = "yuanxiangos";
    S::AuthorizedIdentity identity = {};
    identity.username = {username, sizeof(username) - 1};
    for (unsigned i = 0; i != 32; ++i) identity.public_key[i] = auth_public[i];
    uint8_t output[512] = {};
    S::Writer query(output, sizeof(output));
    if (S::authenticate_public_key(view(auth_query), view(auth_session), identity, query) != S::AuthResult::PublicKeyAccepted) return 190;
    if (!query.result().size || query.result().data[0] != 60) return 191;
    S::Writer request(output, sizeof(output));
    if (S::authenticate_public_key(view(auth_request), view(auth_session), identity, request) != S::AuthResult::Authenticated) return 192;
    if (request.result().size != 1 || request.result().data[0] != 52) return 193;
    uint8_t altered[sizeof(auth_request)];
    for (unsigned i = 0; i != sizeof(altered); ++i) altered[i] = auth_request[i];
    altered[sizeof(altered) - 1] ^= 1;
    S::Writer bad_signature(output, sizeof(output));
    if (S::authenticate_public_key(view(altered), view(auth_session), identity, bad_signature) != S::AuthResult::Rejected) return 194;
    uint8_t other_session[32] = {};
    S::Writer replay(output, sizeof(output));
    if (S::authenticate_public_key(view(auth_request), view(other_session), identity, replay) != S::AuthResult::Rejected) return 195;
    S::Writer noncanonical(output, sizeof(output));
    if (S::authenticate_public_key(view(auth_noncanonical), view(auth_session), identity, noncanonical) != S::AuthResult::Rejected) return 196;
    identity.public_key[0] ^= 1;
    S::Writer wrong_key(output, sizeof(output));
    if (S::authenticate_public_key(view(auth_request), view(auth_session), identity, wrong_key) != S::AuthResult::Rejected) return 197;
    identity.public_key[0] ^= 1;
    const uint8_t other_user[] = "other";
    identity.username = {other_user, sizeof(other_user) - 1};
    S::Writer wrong_user(output, sizeof(output));
    if (S::authenticate_public_key(view(auth_request), view(auth_session), identity, wrong_user) != S::AuthResult::Rejected) return 198;
    identity.username = {username, sizeof(username) - 1};
    for (unsigned i = 0; i != sizeof(auth_request); ++i) {
        S::Writer truncated(output, sizeof(output));
        if (S::authenticate_public_key({auth_request, i}, view(auth_session), identity, truncated) == S::AuthResult::Authenticated) return 199;
    }
    S::Writer insufficient(output, 0);
    if (S::authenticate_public_key(view(auth_request), view(auth_session), identity, insufficient) == S::AuthResult::Authenticated) return 200;
    return 0;
}
