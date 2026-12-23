#ifndef GRAPHOS_SOCKET_SERVICE_H
#define GRAPHOS_SOCKET_SERVICE_H
#include <stdint.h>

namespace GraphOS::Net::Sockets {

// Main-context TCP endpoint service. Handles are owned by a process.
// A positive handle includes a generation to reject stale descriptors.
constexpr unsigned Capacity = 8;
constexpr unsigned BufferCapacity = 8192;

int32_t open(uint32_t owner);
int32_t connect(uint32_t owner, uint32_t handle, uint32_t address, uint16_t port);
int32_t events(uint32_t owner, uint32_t handle);
// Peek does not consume data. Consume only after successful user-memory copy.
int32_t peek(uint32_t owner, uint32_t handle, uint8_t* output, uint32_t bytes);
int32_t consume(uint32_t owner, uint32_t handle, uint32_t bytes);
int32_t write(uint32_t owner, uint32_t handle, const uint8_t* input, uint32_t bytes);
int32_t close(uint32_t owner, uint32_t handle);
// Listening requires authorization from trusted kernel main context.
bool authorize_listener(uint32_t owner, uint16_t port = 2222);
bool listener_active(uint32_t owner, uint16_t port);
int32_t listen(uint32_t owner, uint32_t handle, uint16_t port);
int32_t accept(uint32_t owner, uint32_t handle);
// Diagnostic count of all occupied endpoints, including pending accepts.
unsigned active_count(uint32_t owner);
void release_owner(uint32_t owner);

}
#endif
