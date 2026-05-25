// kernel/fs.h
#ifndef FS_H
#define FS_H

#include <stdint.h>

namespace FS {
    struct Entry {
        const char* name;
        const uint8_t* data;
        uint32_t size;
        bool is_directory;
        const Entry* children;
        uint32_t child_count;
    };

    struct Handle {
        const Entry* entry;
        uint32_t position;
    };

    void init();
    const Entry* root();
    const Entry* find(const char* path);
    int list(const Entry* dir, const Entry** out_entries, int max_entries);
    bool open(const char* path, Handle* handle);
    uint32_t read(Handle* handle, void* buffer, uint32_t size);
    const char* get_name(const Entry* entry);
    bool is_directory(const Entry* entry);
}

#endif
