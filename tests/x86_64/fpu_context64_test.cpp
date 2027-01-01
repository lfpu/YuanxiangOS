#include <cassert>
#include <cstdio>
#include <cstdint>
#include "../../kernel/arch/x86/fpu_context64.h"

namespace F = YuanxiangOS::X86::FpuContext64;

static void policy() {
    assert(F::supported(1, F::FeatureMask));
    assert(!F::supported(0, F::FeatureMask));
    for (uint32_t bit = 0; bit < 32; ++bit)
        if (F::FeatureMask & (1u << bit))
            assert(!F::supported(1, F::FeatureMask & ~(1u << bit)));
    for (uint64_t value = 0; value < 256; ++value) {
        const auto result = F::enabled_cr0(value);
        assert(!(result & (F::Cr0EM | F::Cr0TS)));
        assert((result & (F::Cr0MP | F::Cr0NE)) == (F::Cr0MP | F::Cr0NE));
        constexpr uint64_t changed = F::Cr0MP | F::Cr0NE | F::Cr0EM | F::Cr0TS;
        assert((result & ~changed) == (value & ~changed));
    }
    assert(F::enabled_cr4(0x20) == (0x20 | F::Cr4OSFXSR | F::Cr4OSXMMEXCPT));
    assert(!F::supported_control_state(F::Cr4OSXSAVE));
    assert(F::supported_control_state(F::Cr4OSFXSR));
    std::puts("[PASS] CPUID and legacy control-register policy");
}

static void images() {
    F::Image image;
    for (auto& byte : image.bytes) byte = 0xff;
    assert(!F::initialize(image, 0));
    for (auto byte : image.bytes) assert(byte == 0xff);
    assert(F::initialize(image, F::FallbackMxcsrMask));
    assert(image.bytes[0] == 0x7f && image.bytes[1] == 3);
    assert(F::read32(image, 24) == F::DefaultMxcsr);
    assert(F::read32(image, 28) == F::FallbackMxcsrMask);
    for (size_t i = 2; i < 512; ++i)
        if (i < 24 || i >= 32) assert(image.bytes[i] == 0);
    assert(F::effective_mask(0) == F::FallbackMxcsrMask);
    assert(F::effective_mask(0xffff0000u | F::FallbackMxcsrMask) == F::FallbackMxcsrMask);
    for (uint32_t bit = 0; bit < 32; ++bit) {
        F::write32(image, 24, 1u << bit);
        assert(F::valid_image(image, F::FallbackMxcsrMask) ==
               bool(F::FallbackMxcsrMask & (1u << bit)));
    }
    F::write32(image, 24, 0x80000000u);
    F::write32(image, 28, 0xffffffffu);
    assert(!F::valid_image(image, F::FallbackMxcsrMask));
    std::puts("[PASS] Fresh context zeroing, trusted MXCSR mask and reserved-bit rejection");
}

static void hardware_roundtrip() {
    F::Image original, fresh, observed, pattern, restored;
    F::save(original);
    const uint32_t mask = F::effective_mask(F::read32(original, 28));
    assert(F::valid_mask(mask));
    assert(F::initialize(fresh, mask));
    assert(F::initialize(pattern, mask));
    for (uint32_t i = 160; i < 416; ++i)
        pattern.bytes[i] = static_cast<uint8_t>(i * 37u + 19u);
    F::write32(pattern, 24, F::DefaultMxcsr | 0x2000);
    pattern.bytes[1] = 0x07;
    assert(F::restore(pattern, mask));
    F::save(observed);
    assert(F::restore(fresh, mask));
    F::save(restored);
    bool ok = F::read32(observed, 24) == F::read32(pattern, 24) &&
              observed.bytes[0] == pattern.bytes[0] && observed.bytes[1] == pattern.bytes[1] &&
              F::read32(restored, 24) == F::DefaultMxcsr && restored.bytes[4] == 0;
    for (uint32_t i = 160; i < 416; ++i)
        ok = ok && observed.bytes[i] == pattern.bytes[i] && restored.bytes[i] == 0;
    assert(F::restore(original, mask));
    assert(ok);
    std::puts("[PASS] Actual FXSAVE64/FXRSTOR64, sixteen XMM registers, control words and fresh context isolation");
}

int main() {
    policy();
    images();
    hardware_roundtrip();
    std::puts("[PASS] Legacy AMD64 floating-point context foundation 3/3");
}
