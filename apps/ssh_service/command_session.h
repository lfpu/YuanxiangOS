#ifndef YUANXIANGOS_SSH_COMMAND_SESSION_H
#define YUANXIANGOS_SSH_COMMAND_SESSION_H
#include "socket_stream.h"

namespace YuanxiangOS::SSH {

// Requires successful public-key authentication by the caller.
// A single authenticated session channel supporting restricted exec and shell,
// including PTY interaction and read-only system queries through the shared SDK.
// No forwarding, arbitrary subprocess execution or environment changes.
bool command_session(SocketStream& stream, Transport& transport, uint32_t deadline);

}
#endif
