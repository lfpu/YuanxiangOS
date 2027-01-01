#ifndef YUANXIANGOS_SOCKET_SERVICE_H
#define YUANXIANGOS_SOCKET_SERVICE_H
#include <stdint.h>

namespace YuanxiangOS::Net::Sockets {

// Main-context TCP endpoint service. Handles are owned by a process.
// A positive handle includes a generation to reject stale descriptors.
constexpr unsigned Capacity = 8;
constexpr unsigned BufferCapacity = 8192;

// Full positive handle includes the non-repeating endpoint generation.
constexpr uint32_t MaxGeneration = 0x07ffffffu;
using EventSink = void (*)(uint32_t handle,uint32_t events) noexcept;
// Main-context registration. The sink may only publish metadata hints;
// it must not reenter lwIP, inspect process payloads or run the scheduler.
void set_event_sink(EventSink sink) noexcept;

int32_t open(uint32_t owner);
int32_t connect(uint32_t owner, uint32_t handle, uint32_t address, uint16_t port);
int32_t events(uint32_t owner, uint32_t handle);
// Peek does not consume data. Consume only after successful user-memory copy.
int32_t peek(uint32_t owner, uint32_t handle, uint8_t* output, uint32_t bytes);
int32_t consume(uint32_t owner, uint32_t handle, uint32_t bytes);
int32_t write(uint32_t owner, uint32_t handle, const uint8_t* input, uint32_t bytes);
// Graceful completion is separate from forced lifecycle reclamation.
int32_t finish(uint32_t owner, uint32_t handle);
int32_t close(uint32_t owner, uint32_t handle);
// Listening requires authorization from trusted kernel main context.
bool authorize_listener(uint32_t owner, uint16_t port = 2222);
bool listener_active(uint32_t owner, uint16_t port);
int32_t listen(uint32_t owner, uint32_t handle, uint16_t port);
int32_t accept(uint32_t owner, uint32_t handle);
// Read-only peer metadata for a live, caller-owned connected endpoint.
int32_t peer(uint32_t owner, uint32_t handle, uint32_t& address, uint32_t& port);
// Diagnostic count of all occupied endpoints, including pending accepts.
unsigned active_count(uint32_t owner);
void release_owner(uint32_t owner);

#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
// Supervisor-only diagnostic. Never published through a userspace syscall.
// Observe an already accepted connected socket without altering its state.
uint32_t fixture_connected_handle(uint32_t owner);
#endif

}
#endif
