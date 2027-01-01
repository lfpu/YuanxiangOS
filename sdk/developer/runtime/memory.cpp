// Minimal freestanding compiler support for native YuanxiangOS applications.
// This is not a general-purpose libc and introduces no kernel dependencies.
#include <stddef.h>
#include <stdint.h>

extern "C" void* memset(void* destination, int value, size_t count) noexcept {
    auto* out = static_cast<volatile unsigned char*>(destination);
    const auto byte = static_cast<unsigned char>(value);
    for (size_t i = 0; i < count; ++i) out[i] = byte;
    return destination;
}

extern "C" void* memcpy(void* destination, const void* source, size_t count) noexcept {
    auto* out = static_cast<volatile unsigned char*>(destination);
    const auto* in = static_cast<const volatile unsigned char*>(source);
    for (size_t i = 0; i < count; ++i) out[i] = in[i];
    return destination;
}

extern "C" void* memmove(void* destination, const void* source, size_t count) noexcept {
    auto* out = static_cast<volatile unsigned char*>(destination);
    const auto* in = static_cast<const volatile unsigned char*>(source);
    if (out == in || count == 0) return destination;
    if (reinterpret_cast<uintptr_t>(out) < reinterpret_cast<uintptr_t>(in)) {
        for (size_t i = 0; i < count; ++i) out[i] = in[i];
    } else {
        while (count != 0) { --count; out[count] = in[count]; }
    }
    return destination;
}

extern "C" int memcmp(const void* left, const void* right, size_t count) noexcept {
    const auto* a = static_cast<const volatile unsigned char*>(left);
    const auto* b = static_cast<const volatile unsigned char*>(right);
    for (size_t i = 0; i < count; ++i) {
        const unsigned char x = a[i], y = b[i];
        if (x != y) return static_cast<int>(x) - static_cast<int>(y);
    }
    return 0;
}
