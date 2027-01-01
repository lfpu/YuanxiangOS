#ifndef YUANXIANGOS_VFS_PATH_H
#define YUANXIANGOS_VFS_PATH_H

#include "vfs.h"

namespace YuanxiangOS::Vfs::Path {

constexpr char fold(char value) {
    return value >= 'a' && value <= 'z' ? char(value - 'a' + 'A') : value;
}

// Preserve existing embedded FS case-insensitive lookup and trailing slash
// compatibility. Reject ambiguous components rather than silently traversing.
inline bool normalize(const char* input, char (&output)[PathCapacity]) {
    output[0] = 0;
    if (!input || input[0] != '/') return false;
    uint32_t length = 1;
    while (length < PathCapacity && input[length]) ++length;
    if (length == PathCapacity) return false;
    uint32_t component = 0;
    uint32_t start = 1;
    for (uint32_t i = 1; i <= length; ++i) {
        const char value = input[i];
        if (value == '/' || !value) {
            if (!component && i != length) return false;
            if (component == 1 && input[start] == '.') return false;
            if (component == 2 && input[start] == '.' && input[start + 1] == '.') return false;
            component = 0;
            start = i + 1;
        } else {
            if (static_cast<uint8_t>(value) < 32 || value == 127 || value == '\\') return false;
            if (++component >= NameCapacity) return false;
        }
    }
    if (length > 1 && input[length - 1] == '/') --length;
    for (uint32_t i = 0; i < length; ++i) output[i] = input[i];
    output[length] = 0;
    return true;
}

inline uint32_t length(const char* text) {
    uint32_t size = 0;
    while (text[size]) ++size;
    return size;
}

inline bool equal(const char* a, const char* b) {
    while (*a && fold(*a) == fold(*b)) { ++a; ++b; }
    return fold(*a) == fold(*b);
}

inline bool contains(const char* mount, const char* path) {
    if (mount[0] == '/' && !mount[1]) return path[0] == '/';
    while (*mount) {
        if (!*path || fold(*mount++) != fold(*path++)) return false;
    }
    return !*path || *path == '/';
}

}
#endif
