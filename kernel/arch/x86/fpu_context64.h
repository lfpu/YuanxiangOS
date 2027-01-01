#ifndef YUANXIANGOS_X86_FPU_CONTEXT64_H
#define YUANXIANGOS_X86_FPU_CONTEXT64_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::X86::FpuContext64 {

constexpr uint32_t FeatureMask = (1u << 0) | (1u << 24) | (1u << 25) | (1u << 26);
constexpr uint64_t Cr0MP = 1ULL << 1;
constexpr uint64_t Cr0EM = 1ULL << 2;
constexpr uint64_t Cr0TS = 1ULL << 3;
constexpr uint64_t Cr0NE = 1ULL << 5;
constexpr uint64_t Cr4OSFXSR = 1ULL << 9;
constexpr uint64_t Cr4OSXMMEXCPT = 1ULL << 10;
constexpr uint64_t Cr4OSXSAVE = 1ULL << 18;
constexpr uint32_t DefaultMxcsr = 0x1f80;
constexpr uint32_t FallbackMxcsrMask = 0xffbf;

struct alignas(16) Image {
    uint8_t bytes[512]{};
};
static_assert(sizeof(Image) == 512);
static_assert(alignof(Image) == 16);

constexpr bool supported(uint32_t maximum_leaf, uint32_t features_edx) noexcept {
    return maximum_leaf >= 1 && (features_edx & FeatureMask) == FeatureMask;
}
constexpr uint64_t enabled_cr0(uint64_t original) noexcept {
    return (original | Cr0MP | Cr0NE) & ~(Cr0EM | Cr0TS);
}
constexpr uint64_t enabled_cr4(uint64_t original) noexcept {
    return original | Cr4OSFXSR | Cr4OSXMMEXCPT;
}
constexpr bool supported_control_state(uint64_t cr4) noexcept {
    // Legacy-only implementation must not silently omit enabled extended state.
    return !(cr4 & Cr4OSXSAVE);
}
constexpr uint32_t read32(const Image& image, size_t offset) noexcept {
    return uint32_t(image.bytes[offset]) |
           (uint32_t(image.bytes[offset + 1]) << 8) |
           (uint32_t(image.bytes[offset + 2]) << 16) |
           (uint32_t(image.bytes[offset + 3]) << 24);
}
inline void write32(Image& image, size_t offset, uint32_t value) noexcept {
    for (size_t i = 0; i < 4; ++i)
        image.bytes[offset + i] = static_cast<uint8_t>(value >> (8 * i));
}
constexpr uint32_t effective_mask(uint32_t hardware_mask) noexcept {
    return hardware_mask ? hardware_mask & 0xffffu : FallbackMxcsrMask;
}
constexpr bool valid_mask(uint32_t mask) noexcept {
    return mask && !(mask & ~0xffffu) && (mask & DefaultMxcsr) == DefaultMxcsr;
}
constexpr bool valid_image(const Image& image, uint32_t trusted_mask) noexcept {
    return valid_mask(trusted_mask) && !(read32(image, 24) & ~trusted_mask);
}

// A fresh task must not inherit x87/MMX or XMM data from another task.
// FXSAVE64 layout: FCW at 0, FTW at 4, MXCSR at 24, mask at 28,
// eight x87/MMX slots at 32 and sixteen XMM registers at 160.
inline bool initialize(Image& image, uint32_t trusted_mask) noexcept {
    if (!valid_mask(trusted_mask)) return false;
    for (auto& byte : image.bytes) byte = 0;
    image.bytes[0] = 0x7f;
    image.bytes[1] = 0x03;
    write32(image, 24, DefaultMxcsr);
    write32(image, 28, trusted_mask);
    return true;
}

// Caller owns the CPU and image and establishes IRQ exclusion. These
// instructions require the legacy FPU/SSE control state to be enabled.
// Compile consumers with -mgeneral-regs-only; compiler-generated SIMD
// must never modify a task's live floating-point state.
inline void save(Image& image) noexcept {
    asm volatile("fxsave64 %0" : "+m"(image) :: "memory");
}
inline bool restore(const Image& image, uint32_t trusted_mask) noexcept {
    if (!valid_image(image, trusted_mask)) return false;
    asm volatile("fxrstor64 %0" :: "m"(image) : "memory");
    return true;
}

}
#endif
