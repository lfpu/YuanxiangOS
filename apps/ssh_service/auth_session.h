#ifndef YUANXIANGOS_SSH_AUTH_SESSION_H
#define YUANXIANGOS_SSH_AUTH_SESSION_H

#include "authentication.h"
#include "socket_stream.h"

namespace YuanxiangOS::SSH {

// Requires an established encrypted transport and explicitly provisioned key.
// Returns true only after successful signature verification and delivery of
// SSH_MSG_USERAUTH_SUCCESS. All other paths terminate the transport.
bool authenticate_session(SocketStream& stream, Transport& transport,
                          View session_id, const AuthorizedIdentity& identity,
                          uint32_t deadline);

}
#endif
