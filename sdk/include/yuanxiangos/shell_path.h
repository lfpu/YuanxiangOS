#ifndef YUANXIANGOS_SHELL_PATH_H
#define YUANXIANGOS_SHELL_PATH_H
#include <stdint.h>

namespace YuanxiangOS::Shell {
constexpr unsigned PathCapacity = 128;

// Normalize absolute and relative paths without accessing the filesystem.
// Reject overlong components and prevent traversal above the root.
inline bool normalize_path(const char* cwd, const char* input, char (&out)[PathCapacity]) {
    unsigned n = 1;
    out[0] = '/';
    out[1] = 0;
    if (!cwd || !input || cwd[0] != '/') return false;
    if (input[0] != '/') {
        n = 0;
        while (cwd[n]) {
            if (n >= PathCapacity - 1) return false;
            out[n] = cwd[n];
            ++n;
        }
        out[n] = 0;
    }
    const char* p = input;
    while (*p) {
        while (*p == '/') ++p;
        if (!*p) break;
        const char* start = p;
        unsigned len = 0;
        while (*p && *p != '/') {
            const unsigned char c = static_cast<unsigned char>(*p);
            if (c < 32 || c > 126 || len == 31) return false;
            ++p;
            ++len;
        }
        if (len == 1 && start[0] == '.') continue;
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            while (n > 1 && out[n - 1] != '/') --n;
            if (n > 1) --n;
            out[n] = 0;
            continue;
        }
        const unsigned separator = n > 1 ? 1 : 0;
        if (n + separator + len >= PathCapacity) return false;
        if (separator) out[n++] = '/';
        for (unsigned i = 0; i < len; ++i) out[n++] = start[i];
        out[n] = 0;
    }
    return true;
}
}
#endif
