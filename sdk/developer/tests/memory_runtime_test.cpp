#include <stddef.h>
#include <stdint.h>

extern "C" void* memset(void*, int, size_t) noexcept;
extern "C" void* memcpy(void*, const void*, size_t) noexcept;
extern "C" void* memmove(void*, const void*, size_t) noexcept;
extern "C" int memcmp(const void*, const void*, size_t) noexcept;

int main() {
    unsigned char buffer[16]{};
    const unsigned char source[] = {0, 1, 2, 127, 128, 255};
    if (memset(buffer, 0x1ab, sizeof(buffer)) != buffer) return 1;
    for (unsigned char b : buffer) if (b != 0xab) return 2;
    if (memcpy(buffer + 1, source, sizeof(source)) != buffer + 1) return 3;
    if (memcmp(buffer + 1, source, sizeof(source)) != 0) return 4;
    if (buffer[0] != 0xab || buffer[7] != 0xab) return 5;
    if (memmove(buffer + 2, buffer + 1, sizeof(source)) != buffer + 2) return 6;
    if (memcmp(buffer + 2, source, sizeof(source)) != 0) return 7;
    if (memmove(buffer, buffer + 2, sizeof(source)) != buffer) return 8;
    if (memcmp(buffer, source, sizeof(source)) != 0) return 9;
    if (memmove(buffer, buffer, sizeof(buffer)) != buffer) return 10;
    if (memcmp(buffer, source, 0) != 0) return 11;
    const unsigned char low[] = {0};
    const unsigned char high[] = {255};
    if (memcmp(low, high, 1) >= 0 || memcmp(high, low, 1) <= 0) return 12;
    if (memset(buffer, 0, 0) != buffer || buffer[1] != 1) return 13;
    if (memcpy(buffer, source, 0) != buffer || buffer[1] != 1) return 14;
    if (memmove(buffer + 1, buffer, 0) != buffer + 1 || buffer[1] != 1) return 15;
    return 0;
}
