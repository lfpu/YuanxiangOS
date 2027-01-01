#include <stddef.h>
#include <stdint.h>

/* Minimal user-space runtime. Compile with -fno-builtin. */
void* memcpy(void* destination, const void* source, size_t bytes) {
    unsigned char* d = destination;
    const unsigned char* s = source;
    for (size_t i = 0; i != bytes; ++i) d[i] = s[i];
    return destination;
}

void* memset(void* destination, int value, size_t bytes) {
    unsigned char* d = destination;
    for (size_t i = 0; i != bytes; ++i) d[i] = (unsigned char)value;
    return destination;
}

void* memmove(void* destination, const void* source, size_t bytes) {
    unsigned char* d = destination;
    const unsigned char* s = source;
    if ((uintptr_t)d > (uintptr_t)s) {
        while (bytes) { --bytes; d[bytes] = s[bytes]; }
    } else {
        for (size_t i = 0; i != bytes; ++i) d[i] = s[i];
    }
    return destination;
}

/* Constant-time comparison for equal-length cryptographic values. */
int mem_neq(const void* left, const void* right, size_t bytes) {
    const volatile unsigned char* a = left;
    const volatile unsigned char* b = right;
    unsigned char difference = 0;
    for (size_t i = 0; i != bytes; ++i) difference |= a[i] ^ b[i];
    return difference != 0;
}

void yuanxiangos_secure_zero(void* buffer, size_t bytes) {
    volatile unsigned char* p = buffer;
    for (size_t i = 0; i != bytes; ++i) p[i] = 0;
}
