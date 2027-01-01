#include <stddef.h>

/* Minimal freestanding string operations for the isolated TLS build.
 * memcmp has ordinary libc semantics; it is not a constant-time
 * comparison for secrets. Cryptographic comparisons remain in wolfCrypt. */
int memcmp(const void* left, const void* right, size_t bytes) {
    const unsigned char* a = left;
    const unsigned char* b = right;
    for (size_t i = 0; i < bytes; ++i) {
        if (a[i] != b[i]) return (int)a[i] - (int)b[i];
    }
    return 0;
}

size_t strlen(const char* text) {
    size_t length = 0;
    while (text[length]) ++length;
    return length;
}

int strcmp(const char* left, const char* right) {
    const unsigned char* a = (const unsigned char*)left;
    const unsigned char* b = (const unsigned char*)right;
    while (*a && *a == *b) { ++a; ++b; }
    return (int)*a - (int)*b;
}

int strncmp(const char* left, const char* right, size_t count) {
    const unsigned char* a = (const unsigned char*)left;
    const unsigned char* b = (const unsigned char*)right;
    while (count != 0) {
        if (*a != *b) return (int)*a - (int)*b;
        if (*a == 0) return 0;
        ++a;
        ++b;
        --count;
    }
    return 0;
}

char* strncpy(char* dest, const char* src, size_t count) {
    size_t i = 0;
    while (i < count && src[i] != '\0') {
        dest[i] = src[i];
        ++i;
    }
    while (i < count) dest[i++] = '\0';
    return dest;
}

char* strstr(const char* haystack, const char* needle) {
    if (*needle == '\0') return (char*)haystack;
    for (const char* start = haystack; *start; ++start) {
        const char* h = start;
        const char* n = needle;
        while (*h && *n && *h == *n) { ++h; ++n; }
        if (*n == '\0') return (char*)start;
    }
    return NULL;
}

/* Locale-independent ASCII conversion for certificate names. */
int yuanxiangos_tls_tolower(int value) {
    if (value >= 'A' && value <= 'Z') return value + ('a' - 'A');
    return value;
}

int yuanxiangos_tls_toupper(int value) {
    if (value >= 'a' && value <= 'z') return value - ('a' - 'A');
    return value;
}

int yuanxiangos_tls_isalnum(int value) {
    return (value >= '0' && value <= '9') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z');
}

int yuanxiangos_tls_isascii(int value) {
    return value >= 0 && value <= 127;
}

int yuanxiangos_tls_isspace(int value) {
    return value == ' ' || (value >= '\t' && value <= '\r');
}
