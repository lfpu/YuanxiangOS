#include <stddef.h>
#include <stdint.h>

/* Minimal freestanding C runtime required by the selected lwIP sources.
 * Compile with -fno-builtin to avoid recursive compiler substitutions.
 */
void* memcpy(void* destination, const void* source, size_t size) {
    unsigned char* d = destination;
    const unsigned char* s = source;
    for (size_t i = 0; i != size; ++i) d[i] = s[i];
    return destination;
}

void* memset(void* destination, int value, size_t size) {
    unsigned char* d = destination;
    for (size_t i = 0; i != size; ++i) d[i] = (unsigned char)value;
    return destination;
}

void* memmove(void* destination, const void* source, size_t size) {
    unsigned char* d = destination;
    const unsigned char* s = source;
    if ((uintptr_t)d > (uintptr_t)s) {
        while (size) { --size; d[size] = s[size]; }
    } else {
        for (size_t i = 0; i != size; ++i) d[i] = s[i];
    }
    return destination;
}

int memcmp(const void* left, const void* right, size_t size) {
    const unsigned char* a = left;
    const unsigned char* b = right;
    for (size_t i = 0; i != size; ++i) {
        if (a[i] != b[i]) return (int)a[i] - (int)b[i];
    }
    return 0;
}

size_t strlen(const char* text) {
    size_t length = 0;
    while (text[length]) ++length;
    return length;
}

int strcmp(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char* a, const char* b, size_t size) {
    while (size) {
        int difference = (unsigned char)*a - (unsigned char)*b;
        if (difference || !*a) return difference;
        ++a; ++b; --size;
    }
    return 0;
}

char* strncpy(char* destination, const char* source, size_t size) {
    size_t i = 0;
    for (; i != size && source[i]; ++i) destination[i] = source[i];
    for (; i != size; ++i) destination[i] = 0;
    return destination;
}

int atoi(const char* text) {
    while (*text == ' ' || *text == '\t' || *text == '\n' || *text == '\r' || *text == '\v' || *text == '\f') ++text;
    int negative = (*text == '-');
    if (*text == '+' || *text == '-') ++text;
    unsigned value = 0;
    unsigned limit = negative ? 2147483648u : 2147483647u;
    for (;;) {
        unsigned digit = (unsigned)(*text - '0');
        if (digit > 9) break;
        if (value > (limit - digit) / 10u) return negative ? (-2147483647 - 1) : 2147483647;
        value = value * 10u + digit;
        ++text;
    }
    if (negative && value == 2147483648u) return -2147483647 - 1;
    return negative ? -(int)value : (int)value;
}

/* Freestanding strtol with base detection and overflow saturation. */
static unsigned long yuanxiangos_digit(unsigned char c) {
    unsigned long n = (unsigned long)c - '0';
    if (n <= 9ul) return n;
    n = (unsigned long)(c | 32u) - 'a';
    if (n <= 25ul) return n + 10ul;
    return 255ul;
}

long strtol(const char* text, char** end, int base) {
    const char* original = text;
    if (end) *end = (char*)original;
    if (base != 0 && (base < 2 || base > 36)) return 0;
    while (*text == ' ' || *text == '\t' || *text == '\n' || *text == '\r' || *text == '\v' || *text == '\f') ++text;
    const int negative = (*text == '-');
    if (*text == '+' || *text == '-') ++text;
    if ((base == 0 || base == 16) && text[0] == '0' &&
        (text[1] == 'x' || text[1] == 'X') && yuanxiangos_digit((unsigned char)text[2]) <= 15u) {
        base = 16;
        text += 2;
    }
    if (base == 0) base = *text == '0' ? 8 : 10;
    const unsigned long positive_limit = (unsigned long)__LONG_MAX__;
    const unsigned long limit = positive_limit + (negative ? 1ul : 0ul);
    unsigned long value = 0;
    int converted = 0, overflow = 0;
    for (;;) {
        const unsigned long digit = yuanxiangos_digit((unsigned char)*text);
        if (digit >= (unsigned long)base) break;
        converted = 1;
        if (value > (limit - digit) / (unsigned long)base) overflow = 1;
        else if (!overflow) value = value * (unsigned long)base + digit;
        ++text;
    }
    if (!converted) return 0;
    if (end) *end = (char*)text;
    if (overflow) return negative ? (-__LONG_MAX__ - 1l) : __LONG_MAX__;
    if (negative && value == positive_limit + 1ul) return -__LONG_MAX__ - 1l;
    return negative ? -(long)value : (long)value;
}
