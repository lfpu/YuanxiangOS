#ifndef YUANXIANGOS_NET_E1000_H
#define YUANXIANGOS_NET_E1000_H

#include <stdint.h>

namespace YuanxiangOS::Net::E1000 {

// Kernel main context only. Frame lengths exclude the Ethernet FCS.
constexpr uint16_t MaxFrameBytes = 1514;
bool initialize();
// Main context only, before Link/lwIP attachment and IRQ subscription.
bool stop_before_attach();
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
bool lifecycle_test();
#endif
#if defined(__x86_64__)
// Must run after the platform has selected PIC or APIC delivery.
void configure_interrupts_from_boot();
#endif
bool link_up();
uint64_t wake_delay_ns(uint64_t now_ns);
bool mac_address(uint8_t (&out)[6]);
bool transmit(const uint8_t* frame, uint16_t length);

// The frame pointer is valid only during the callback. The handler must not
// recursively call poll(). The budget bounds all consumed RX descriptors.
using Receive = void (*)(const uint8_t* frame, uint16_t length);
void poll(Receive receive, uint32_t budget);

}
#endif
