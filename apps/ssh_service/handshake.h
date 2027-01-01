#ifndef YUANXIANGOS_SSH_HANDSHAKE_H
#define YUANXIANGOS_SSH_HANDSHAKE_H
#include "socket_stream.h"
#include "server_exchange.h"

namespace YuanxiangOS::SSH {

// Large session workspace: allocate in static user-space storage, not on stack.
struct HandshakeWorkspace {
    uint8_t client_identification[255];
    uint8_t client_kexinit[MaxPacketBytes];
    uint8_t server_kexinit[1024];
    uint8_t reply[256];
};

bool handshake(SocketStream& stream, Transport& transport,
               const HostIdentity& identity, HandshakeWorkspace& workspace,
               uint8_t (&session_id)[32], uint32_t deadline);

}
#endif
