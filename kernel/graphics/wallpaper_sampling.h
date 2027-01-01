#ifndef YUANXIANGOS_WALLPAPER_SAMPLING_H
#define YUANXIANGOS_WALLPAPER_SAMPLING_H
#include <stdint.h>

namespace YuanxiangOS::Graphics::Wallpaper {

// Integer bilinear sampling. Coordinates use unsigned Q8 fixed point.
constexpr uint32_t mix_rgb(uint32_t a, uint32_t b, unsigned fraction) {
    const unsigned inverse = 256u - fraction;
    const unsigned r = (((a >> 16) & 255u) * inverse + ((b >> 16) & 255u) * fraction + 128u) >> 8;
    const unsigned g = (((a >> 8) & 255u) * inverse + ((b >> 8) & 255u) * fraction + 128u) >> 8;
    const unsigned bl = ((a & 255u) * inverse + (b & 255u) * fraction + 128u) >> 8;
    return (r << 16) | (g << 8) | bl;
}

struct Mapping {
    uint32_t step = 0;
    uint32_t offset_x = 0;
    uint32_t offset_y = 0;
};

// Aspect-preserving centered cover, matching the original SVG slice layout.
constexpr Mapping cover(unsigned sw, unsigned sh, unsigned dw, unsigned dh) {
    if (!sw || !sh || !dw || !dh) return {};
    const uint32_t sx = uint32_t((uint64_t(sw) << 16) / dw);
    const uint32_t sy = uint32_t((uint64_t(sh) << 16) / dh);
    const uint32_t step = sx < sy ? sx : sy;
    return {step,
        uint32_t(((uint64_t(sw) << 16) - uint64_t(step) * dw) / 2),
        uint32_t(((uint64_t(sh) << 16) - uint64_t(step) * dh) / 2)};
}

inline uint32_t sample(const uint32_t* image, unsigned width, unsigned height, uint32_t qx, uint32_t qy) {
    if (!image || !width || !height) return 0;
    const uint32_t max_x = (width - 1u) << 8;
    const uint32_t max_y = (height - 1u) << 8;
    if (qx > max_x) qx = max_x;
    if (qy > max_y) qy = max_y;
    const unsigned x = qx >> 8, y = qy >> 8;
    const unsigned x1 = x + 1u < width ? x + 1u : x;
    const unsigned y1 = y + 1u < height ? y + 1u : y;
    const uint32_t top = mix_rgb(image[y * width + x], image[y * width + x1], qx & 255u);
    const uint32_t bottom = mix_rgb(image[y1 * width + x], image[y1 * width + x1], qx & 255u);
    return mix_rgb(top, bottom, qy & 255u);
}

static_assert(mix_rgb(0, 0xffffffu, 128) == 0x808080u);
static_assert(cover(1440, 900, 1920, 1080).step == 49152u);

}
#endif
