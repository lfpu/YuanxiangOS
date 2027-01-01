#ifndef YUANXIANGOS_NET_VIRTIO_NET_H
#define YUANXIANGOS_NET_VIRTIO_NET_H

#include "link.h"

namespace YuanxiangOS::Net::VirtioNet {

// Modern PCI VirtIO network backend. The initial implementation uses
// one in-flight receive/transmit chain per queue, with default polling
// and optional AMD64 PIC INTx or APIC MSI-X RX completion notifications.
// Public operations execute in the kernel main context.
bool initialize();
#if defined(__x86_64__)
void configure_interrupts_from_boot();
#endif
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
// Run only before Link/lwIP attachment.
bool lifecycle_test();
#endif
bool ready();
bool link_up();
uint64_t wake_delay_ns(uint64_t now_ns);
bool mac_address(uint8_t (&out)[6]);
bool transmit(const uint8_t* frame, uint16_t length);
void poll(Link::Receive receive, uint32_t budget);
void shutdown();

}
#endif
