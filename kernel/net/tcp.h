#ifndef YUANXIANGOS_NET_TCP_H
#define YUANXIANGOS_NET_TCP_H

#include <stdint.h>

namespace YuanxiangOS::Net::TCP {

// First TCP milestone: validate inbound segments and reject closed ports.
// No listening sockets or SSH service are enabled yet.
// The IPv4 header is validated by the caller. TCP checks its own checksum.
// All operations execute in kernel main context.
using Transmit = bool (*)(uint32_t destination_ip, const uint8_t destination_mac[6],
                          const uint8_t* segment, uint16_t length);

void receive(uint32_t source_ip, uint32_t destination_ip,
             const uint8_t source_mac[6], const uint8_t* segment,
             uint16_t length, Transmit transmit);

}
#endif
