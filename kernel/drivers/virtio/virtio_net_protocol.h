#ifndef YUANXIANGOS_VIRTIO_NET_PROTOCOL_H
#define YUANXIANGOS_VIRTIO_NET_PROTOCOL_H

#include <stdint.h>

namespace YuanxiangOS::Virtio::NetProtocol {

constexpr uint16_t Vendor = 0x1af4;
constexpr uint16_t ModernDevice = 0x1041;
constexpr uint16_t ReceiveQueue = 0;
constexpr uint16_t TransmitQueue = 1;
constexpr uint32_t FeatureMac = 1u << 5;
constexpr uint32_t FeatureStatus = 1u << 16;
constexpr uint16_t StatusLinkUp = 1;
constexpr uint16_t EthernetHeaderBytes = 14;
constexpr uint16_t MaxFrameBytes = 1514;
constexpr uint32_t ReceiveBufferBytes = 2048;
constexpr uint32_t TransmitBufferBytes = 2048;

// Modern VirtIO 1.x network header. The num_buffers field is present
// with VERSION_1 even when mergeable receive buffers are not negotiated.
// Offloading and mergeable receive buffers are deliberately disabled.
struct __attribute__((packed)) Header {
    uint8_t flags;
    uint8_t gso_type;
    uint16_t hdr_len;
    uint16_t gso_size;
    uint16_t csum_start;
    uint16_t csum_offset;
    uint16_t num_buffers;
};

struct __attribute__((packed)) Configuration {
    uint8_t mac[6];
    uint16_t status;
};

static_assert(sizeof(Header) == 12, "Modern VirtIO-net header layout");
static_assert(sizeof(Configuration) == 8, "VirtIO-net MAC and link status layout");
static_assert(sizeof(Header) + MaxFrameBytes <= ReceiveBufferBytes, "Receive capacity");
static_assert(sizeof(Header) + MaxFrameBytes <= TransmitBufferBytes, "Transmit capacity");

}
#endif
