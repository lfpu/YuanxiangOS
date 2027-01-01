#ifndef YUANXIANGOS_VIRTIO_BLK_PROTOCOL_H
#define YUANXIANGOS_VIRTIO_BLK_PROTOCOL_H

#include <stdint.h>

namespace YuanxiangOS::Virtio::BlockProtocol {

constexpr uint16_t Vendor = 0x1af4;
constexpr uint16_t ModernDevice = 0x1042;
constexpr uint16_t RequestQueue = 0;
constexpr uint32_t FeatureReadOnly = 1u << 5;
constexpr uint32_t FeatureBlockSize = 1u << 6;
constexpr uint32_t FeatureFlush = 1u << 9;
constexpr uint32_t RequestRead = 0;
constexpr uint32_t RequestWrite = 1;
constexpr uint32_t RequestFlush = 4;
constexpr uint8_t StatusOk = 0;
constexpr uint8_t StatusIoError = 1;
constexpr uint8_t StatusUnsupported = 2;
constexpr uint8_t StatusPending = 0xff;
constexpr uint32_t SectorBytes = 512;

struct __attribute__((packed)) RequestHeader {
    uint32_t type;
    uint32_t reserved;
    uint64_t sector;
};

constexpr uint32_t HeaderOffset = 0;
constexpr uint32_t DataOffset = sizeof(RequestHeader);
constexpr uint32_t DataCapacity = 4096;
constexpr uint32_t StatusOffset = DataOffset + DataCapacity;
constexpr uint32_t BufferBytes = StatusOffset + 1;
static_assert(sizeof(RequestHeader) == 16, "VirtIO block request header layout");
static_assert(DataCapacity % SectorBytes == 0, "Sector alignment");

}
#endif
