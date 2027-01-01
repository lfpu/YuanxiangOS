#ifndef YUANXIANGOS_SSH_AUTHENTICATION_H
#define YUANXIANGOS_SSH_AUTHENTICATION_H
#include "wire.h"

namespace YuanxiangOS::SSH {

struct AuthorizedIdentity {
    View username;
    uint8_t public_key[32];
};

enum class AuthResult {
    Malformed,
    Rejected,
    PublicKeyAccepted,
    Authenticated
};

// Called only after encrypted transport establishment and acceptance of
// the ssh-userauth service. A successful unsigned query is NOT login.
AuthResult authenticate_public_key(View request, View session_id,
                                  const AuthorizedIdentity& authorized,
                                  Writer& response);

}
#endif
