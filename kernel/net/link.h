#ifndef YUANXIANGOS_NET_LINK_H
#define YUANXIANGOS_NET_LINK_H

#include <stdint.h>

namespace YuanxiangOS::Net::Link {

// Common Ethernet-frame interface for wired NICs and future Wi-Fi adapters.
// A Wi-Fi driver must complete association, authentication and 802.11-to-
// Ethernet frame conversion before exposing itself through this interface.
// All operations currently execute in kernel main context.
constexpr uint16_t MaxFrameBytes = 1514;
using Receive = void (*)(const uint8_t* frame, uint16_t length);

struct Driver {
    bool (*link_up)();
    bool (*mac_address)(uint8_t (&out)[6]);
    bool (*transmit)(const uint8_t* frame, uint16_t length);
    void (*poll)(Receive receive, uint32_t budget);
    // Optional advisory RX service bound, queried only in BSP main context.
    // Zero means immediate service; UINT64_MAX means no RX deadline.
    // Missing providers retain the existing 10ms polling bound.
    uint64_t (*wake_delay_ns)(uint64_t now_ns) = nullptr;
};

// Register a single active link. Switching devices is deliberately not yet
// supported; a future network manager must quiesce DMA and flush ARP/TCP state.
bool register_driver(const Driver& driver);
bool ready();
bool link_up();
bool mac_address(uint8_t (&out)[6]);
bool transmit(const uint8_t* frame, uint16_t length);
void poll(Receive receive, uint32_t budget);
uint64_t wake_delay_ns(uint64_t now_ns);

}
#endif
