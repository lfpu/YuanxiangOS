#ifndef YUANXIANGOS_VIRTIO_GPU_PROTOCOL_H
#define YUANXIANGOS_VIRTIO_GPU_PROTOCOL_H
#include <stdint.h>

namespace YuanxiangOS {
namespace Graphics {
namespace VirtioProtocol {

constexpr uint16_t Vendor=0x1af4;
constexpr uint16_t GPUDevice=0x1050;
constexpr uint8_t StatusAcknowledge=1;
constexpr uint8_t StatusDriver=2;
constexpr uint8_t StatusDriverOK=4;
constexpr uint8_t StatusFeaturesOK=8;
constexpr uint8_t StatusFailed=128;
constexpr uint32_t FeatureVersion1=1u;
constexpr uint16_t DescriptorNext=1;
constexpr uint16_t DescriptorWrite=2;
constexpr uint16_t QueueNoInterrupt=1;
constexpr uint16_t ControlQueue=0;
constexpr uint16_t CursorQueue=1;
constexpr uint16_t QueueCapacity=64;
constexpr uint32_t ResourceID=1;
constexpr uint32_t FormatB8G8R8X8=2; // Little-endian RGB888 composition pixels, unused high byte.
constexpr uint32_t FormatB8G8R8A8=1;
constexpr uint32_t FlagFence=1;

enum Command : uint32_t {
    GetDisplayInfo=0x0100,
    ResourceCreate2D=0x0101,
    ResourceUnref=0x0102,
    SetScanout=0x0103,
    ResourceFlush=0x0104,
    TransferToHost2D=0x0105,
    ResourceAttachBacking=0x0106,
    ResourceDetachBacking=0x0107,
    ResponseOK=0x1100,
    ResponseDisplayInfo=0x1101
};

struct __attribute__((packed)) ControlHeader {
    uint32_t type,flags;
    uint64_t fence_id;
    uint32_t context_id;
    uint8_t ring_index;
    uint8_t padding[3];
};
struct __attribute__((packed)) Rect {
    uint32_t x,y,width,height;
};
struct __attribute__((packed)) DisplayMode {
    Rect rect;
    uint32_t enabled,flags;
};
struct __attribute__((packed)) DisplayInfoResponse {
    ControlHeader header;
    DisplayMode modes[16];
};
struct __attribute__((packed)) Create2D {
    ControlHeader header;
    uint32_t resource_id,format,width,height;
};
struct __attribute__((packed)) Unref {
    ControlHeader header;
    uint32_t resource_id,padding;
};
struct __attribute__((packed)) Scanout {
    ControlHeader header;
    Rect rect;
    uint32_t scanout_id,resource_id;
};
struct __attribute__((packed)) Flush {
    ControlHeader header;
    Rect rect;
    uint32_t resource_id,padding;
};
struct __attribute__((packed)) Transfer2D {
    ControlHeader header;
    Rect rect;
    uint64_t offset;
    uint32_t resource_id,padding;
};
struct __attribute__((packed)) MemoryEntry {
    uint64_t address;
    uint32_t length,padding;
};
struct __attribute__((packed)) AttachBacking {
    ControlHeader header;
    uint32_t resource_id,entry_count;
    MemoryEntry entry;
};
struct __attribute__((packed)) Descriptor {
    uint64_t address;
    uint32_t length;
    uint16_t flags,next;
};
struct __attribute__((packed)) UsedElement {
    uint32_t id,length;
};
struct __attribute__((packed)) AvailableRing {
    uint16_t flags,index;
    uint16_t ring[QueueCapacity];
};
struct __attribute__((packed)) UsedRing {
    uint16_t flags,index;
    UsedElement ring[QueueCapacity];
};

static_assert(sizeof(ControlHeader)==24,"GPU wire header");
static_assert(sizeof(Descriptor)==16,"Virtqueue descriptor");
static_assert(sizeof(Create2D)==40,"GPU resource creation");
static_assert(sizeof(Transfer2D)==56,"GPU transfer command");
static_assert(sizeof(AttachBacking)==48,"GPU attach command");
static_assert(sizeof(DisplayInfoResponse)==408,"GPU display response");

}
}
}
#endif
