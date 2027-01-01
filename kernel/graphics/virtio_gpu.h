#ifndef YUANXIANGOS_VIRTIO_GPU_H
#define YUANXIANGOS_VIRTIO_GPU_H
#include <stdint.h>
#include "pci.h"

namespace YuanxiangOS {
namespace Graphics {

// VirtIO GPU 2D scanout backend. CPU composition remains available.
// A detected device is not considered accelerated until queue negotiation,
// resource creation, backing attachment and scanout initialization succeed.
class VirtioGPU {
public:
    static bool initialize(const PCIDevice& device,int width,int height);
    static bool ready();
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
// Run before publishing the graphics backend to Pacific.
static bool lifecycle_test(const PCIDevice& device,int width,int height);
#endif
    static bool present(const uint32_t* pixels,int stride,int x,int y,int w,int h);
    static void shutdown();
};

}
}
#endif
