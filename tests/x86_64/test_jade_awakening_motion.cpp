#include "../../kernel/graphics/jade_awakening_motion.h"
#include <cassert>
#include <cstdio>
#include <cmath>

using namespace YuanxiangOS::BootPresentation::Motion;

int main() {
    for (uint64_t t = 0; t <= 500; ++t) {
        const auto f = sample(t);
        assert(f.background_alpha == 0);
        assert(f.jade_alpha == 0);
        assert(f.slogan_alpha == 0);
    }
    puts("PASS: black silence phase");

    auto previous = sample(500);
    for (uint64_t t = 501; t <= 2800; ++t) {
        const auto f = sample(t);
        assert(f.background_alpha >= previous.background_alpha);
        assert(f.jade_alpha >= previous.jade_alpha);
        assert(f.offset_y <= previous.offset_y);
        assert(f.offset_y >= 0 && f.offset_y <= RiseDistance);
        assert(f.slogan_alpha == 0 && f.angle == 0);
        previous = f;
    }
    assert(previous.background_alpha == 255);
    assert(previous.jade_alpha == 255 && previous.offset_y == 0);
    puts("PASS: background fade and intact Jade Bi rise");

    for (uint64_t t = 2800; t <= 3200; ++t) {
        const auto f = sample(t);
        assert(f.jade_alpha == 255 && f.offset_y == 0);
        assert(f.slogan_alpha == 0 && f.angle == 0);
    }
    puts("PASS: stillness phase");

    previous = sample(3200);
    for (uint64_t t = 3201; t <= 4000; ++t) {
        const auto f = sample(t);
        assert(f.slogan_alpha >= previous.slogan_alpha);
        assert(f.angle == 0 && f.offset_y == 0 && f.jade_alpha == 255);
        previous = f;
    }
    assert(previous.slogan_alpha == 255);
    puts("PASS: slogan reveal");

    for (uint64_t t = 4000; t < 34000; ++t) {
        const auto f = sample(t);
        assert(f.angle >= previous.angle && f.angle < 1024);
        assert(f.jade_alpha == 255 && f.slogan_alpha == 255);
        previous = f;
    }
    assert(sample(11500).angle == 256);
    assert(sample(19000).angle == 512);
    assert(sample(26500).angle == 768);
    assert(sample(34000).angle == 0);
    assert(sample(41500).angle == 256);
    puts("PASS: 30-second clockwise rotation and wraparound");

    double maximum_error = 0;
    for (unsigned a = 0; a < 1024; ++a) {
        const double expected = std::sin(a * 6.28318530717958647692 / 1024.0);
        const double actual = sine(static_cast<uint16_t>(a)) / 16384.0;
        const double error = std::fabs(expected - actual);
        if (error > maximum_error) maximum_error = error;
        assert(error < 0.003);
    }
    std::printf("PASS: fixed-point rotation, max error %.8f\n", maximum_error);

    for (uint64_t t = 0; t <= 64000; t += 17) {
        const auto f = sample(t, true);
        assert(f.background_alpha == 255 && f.jade_alpha == 255);
        assert(f.slogan_alpha == 255 && f.offset_y == 0 && f.angle == 0);
    }
    puts("PASS: static/reduced-motion timeline");

    assert(!frame_due(0, 0));
    assert(!frame_due(33, 0));
    assert(frame_due(34, 0));
    assert(!frame_due(10, 20));
    assert(frame_due(UINT64_MAX, UINT64_MAX - 34));
    assert(mix(0, InkBackground, 0) == 0);
    assert(mix(0, InkBackground, 255) == InkBackground);
    assert(mix(0xffffff, 0, 255) == 0);
    assert(mix(0, 0xffffff, 128) == 0x808080u);
    assert(sample(UINT64_MAX).angle < 1024);
    puts("PASS: frame rate limit, interpolation and extreme timestamp safety");
    puts("PASS: all Jade Awakening host motion tests");
    return 0;
}
