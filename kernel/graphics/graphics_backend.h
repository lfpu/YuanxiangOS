#ifndef YUANXIANGOS_GRAPHICS_BACKEND_H
#define YUANXIANGOS_GRAPHICS_BACKEND_H
#include <stdint.h>

namespace YuanxiangOS {
namespace Graphics {

enum class BackendKind : uint8_t {
    SoftwareFramebuffer,
    VirtioGPU2D,
    SVGA2D,
    VBEPageFlip
};

struct BackendInfo {
    BackendKind kind;
    const char* name;
    bool accelerated_transfer;
    bool accelerated_composition;
    bool hardware_cursor;
};

// Presentation backends consume an RGB888 software composition surface.
// A device must initialize successfully before becoming the active backend.
// Failed or unsupported device initialization retains the boot framebuffer.
struct Backend {
    BackendInfo info;
    bool (*present)(const uint32_t* pixels,int stride,int x,int y,int w,int h);
};

class GraphicsBackend {
public:
    static void initialize();
    static const BackendInfo& info();
    static bool present(const uint32_t* pixels,int stride,int x,int y,int w,int h);
    static void use_software();
    static bool activate(const Backend& backend);
};

}
}
#endif
