#ifndef GRAPHOS_SSH_COMMAND_SESSION_H
#define GRAPHOS_SSH_COMMAND_SESSION_H
#include "socket_stream.h"

namespace GraphOS::SSH {

// Requires successful public-key authentication by the caller.
// A single session channel, restricted exec or line-oriented shell, no PTY,
// forwarding, subprocess execution, environment changes or file access.
bool command_session(SocketStream& stream, Transport& transport, uint32_t deadline);

}
#endif
