#ifndef YUANXIANGOS_JADE_AWAKENING_MOTION_H
#define YUANXIANGOS_JADE_AWAKENING_MOTION_H

#include <stdint.h>

// Pure visual timeline. No hardware access, scheduler, allocation or waiting.
// A completed timeline never implies that the operating system is ready.
namespace YuanxiangOS::BootPresentation::Motion {

inline constexpr uint32_t SilenceEndMs = 500;
inline constexpr uint32_t BackgroundEndMs = 1500;
inline constexpr uint32_t RiseStartMs = 1000;
inline constexpr uint32_t RiseEndMs = 2800;
inline constexpr uint32_t SloganStartMs = 3200;
inline constexpr uint32_t RotationStartMs = 4000;
inline constexpr uint32_t RotationPeriodMs = 30000;
inline constexpr uint32_t MinimumFrameIntervalMs = 34;
inline constexpr int RiseDistance = 70;
inline constexpr uint32_t InkBackground = 0x171e1bu;
inline constexpr uint32_t SloganColor = 0xede8dbu;

struct Frame {
    uint8_t background_alpha;
    uint8_t jade_alpha;
    uint8_t slogan_alpha;
    int16_t offset_y;
    uint16_t angle;
};

constexpr uint32_t progress(uint64_t elapsed, uint32_t start, uint32_t end) {
    if (elapsed <= start) return 0;
    if (elapsed >= end) return 255;
    return static_cast<uint32_t>((elapsed - start) * 255u / (end - start));
}

constexpr uint32_t ease_out(uint32_t value) {
    const uint32_t inverse = 255u - value;
    return 255u - (inverse * inverse * inverse + 32512u) / 65025u;
}

constexpr Frame static_frame() {
    return {255, 255, 255, 0, 0};
}

constexpr Frame sample(uint64_t elapsed, bool reduced_motion = false) {
    if (reduced_motion) return static_frame();
    const uint32_t rise = ease_out(progress(elapsed, RiseStartMs, RiseEndMs));
    const uint64_t rotation = elapsed > RotationStartMs ?
        (elapsed - RotationStartMs) % RotationPeriodMs : 0;
    return {
        static_cast<uint8_t>(progress(elapsed, SilenceEndMs, BackgroundEndMs)),
        static_cast<uint8_t>(rise),
        static_cast<uint8_t>(progress(elapsed, SloganStartMs, RotationStartMs)),
        static_cast<int16_t>((RiseDistance * (255u - rise) + 127u) / 255u),
        static_cast<uint16_t>(rotation * 1024u / RotationPeriodMs)
    };
}

constexpr uint32_t mix(uint32_t background, uint32_t foreground, uint8_t alpha) {
    const uint32_t inverse = 255u - alpha;
    const uint32_t r = (((background >> 16) & 255u) * inverse + ((foreground >> 16) & 255u) * alpha + 127u) / 255u;
    const uint32_t g = (((background >> 8) & 255u) * inverse + ((foreground >> 8) & 255u) * alpha + 127u) / 255u;
    const uint32_t b = ((background & 255u) * inverse + (foreground & 255u) * alpha + 127u) / 255u;
    return (r << 16) | (g << 8) | b;
}

// Fixed-point trigonometry for clockwise inverse texture mapping.
// Angle units: 1024 per full turn. Output: signed Q14.
constexpr int32_t sine(uint16_t angle) {
    const uint32_t phase = angle & 1023u;
    const bool negative = phase >= 512u;
    const uint32_t x = phase & 511u;
    const uint32_t p = x * (512u - x);
    const uint32_t numerator = 16u * p;
    const uint32_t denominator = 5u * 512u * 512u - 4u * p;
    const int32_t result = static_cast<int32_t>((uint64_t(numerator) * 16384u) / denominator);
    return negative ? -result : result;
}

constexpr int32_t cosine(uint16_t angle) {
    return sine(static_cast<uint16_t>(angle + 256u));
}

constexpr bool frame_due(uint64_t now, uint64_t previous) {
    return now >= previous && now - previous >= MinimumFrameIntervalMs;
}

static_assert(sample(0).jade_alpha == 0);
static_assert(sample(500).background_alpha == 0);
static_assert(sample(1500).background_alpha == 255);
static_assert(sample(1000).offset_y == 70);
static_assert(sample(2800).offset_y == 0);
static_assert(sample(2800).jade_alpha == 255);
static_assert(sample(3200).slogan_alpha == 0);
static_assert(sample(4000).slogan_alpha == 255);
static_assert(sample(11500).angle == 256);
static_assert(sample(34000).angle == 0);
static_assert(sample(0, true).slogan_alpha == 255);
static_assert(sine(0) == 0 && sine(256) == 16384 && sine(768) == -16384);
static_assert(!frame_due(33, 0) && frame_due(34, 0));
static_assert(mix(0, InkBackground, 255) == InkBackground);

}
#endif
