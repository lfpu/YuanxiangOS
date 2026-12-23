#ifndef GRAPHOS_NET_E1000_H
#define GRAPHOS_NET_E1000_H

#include <stdint.h>

namespace GraphOS::Net::E1000 {

// Kernel main context only. Frame lengths exclude the Ethernet FCS.
constexpr uint16_t MaxFrameBytes = 1514;
bool initialize();
bool link_up();
bool mac_address(uint8_t (&out)[6]);
bool transmit(const uint8_t* frame, uint16_t length);

// The frame pointer is valid only during the callback. The handler must not
// recursively call poll(). The budget bounds all consumed RX descriptors.
using Receive = void (*)(const uint8_t* frame, uint16_t length);
void poll(Receive receive, uint32_t budget);

}
#endif
