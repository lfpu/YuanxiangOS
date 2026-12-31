#ifndef GRAPHOS_LWIP_ADAPTER_H
#define GRAPHOS_LWIP_ADAPTER_H
#include <stdint.h>

namespace GraphOS::Net::Lwip {

// Main-context only. A zero address requests DHCP.
bool initialize(uint32_t address, uint32_t mask, uint32_t gateway);
void poll();
// Main-context deadline snapshot; does not execute protocol timers.
uint64_t wake_delay_ns(uint64_t now_ns);
bool ready();
uint32_t address();
uint32_t netmask();
uint32_t gateway();
bool connected();

}
#endif
