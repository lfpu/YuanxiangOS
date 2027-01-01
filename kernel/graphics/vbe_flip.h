#ifndef YUANXIANGOS_VBE_FLIP_H
#define YUANXIANGOS_VBE_FLIP_H
#include <stdint.h>
#include "pci.h"

namespace YuanxiangOS {
namespace Graphics {

// Double-page presentation for compatible Bochs/VBox VBE DISPI devices.
// The CPU compositor remains unchanged. No claim of GPU composition.
class VBEFlip {
public:
    static bool initialize(const PCIDevice& dev,uintptr_t framebuffer,int width,int height,int pitch);
    static bool present(const uint32_t* pixels,int stride,int x,int y,int w,int h);
    static bool ready();
    static uint32_t diagnostic_stage();
    static uint32_t copied_pixels();
    static uint32_t shadow_bytes();
    static void reset_copy_stats();
    static uint16_t diagnostic_register(uint16_t index);
};

}
}
#endif
