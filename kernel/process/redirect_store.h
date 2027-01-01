#ifndef YUANXIANGOS_PROCESS_REDIRECT_STORE_H
#define YUANXIANGOS_PROCESS_REDIRECT_STORE_H

#include <stdint.h>

namespace YuanxiangOS::Process::Redirect {

// Volatile session-owned storage. Never writes a block device or VFS mount.
constexpr uint32_t MaxFiles = 8;
constexpr uint32_t MaxFileBytes = 65536;
constexpr uint32_t MaxNameBytes = 64;
constexpr uint32_t MaxFilesPerOwner = 2;

enum class Result : uint8_t {
    Ok, InvalidArgument, NotFound, CapacityExceeded, Busy, PermissionDenied
};

inline bool valid_path(const char* path) {
    if (!path) return false;
    constexpr char prefix[] = "/tmp/";
    for (uint32_t i = 0; i < sizeof(prefix) - 1; ++i)
        if (path[i] != prefix[i]) return false;
    const char* name = path + sizeof(prefix) - 1;
    uint32_t length = 0;
    while (length < MaxNameBytes && name[length]) {
        const char c = name[length++];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
    }
    if (!length || length == MaxNameBytes) return false;
    if (name[0] == '.' && (length == 1 || (length == 2 && name[1] == '.'))) return false;
    return true;
}
// Fixed-capacity transactional store. A pending writer never modifies
// the committed image until publication succeeds.
class Store {
    struct File {
        uint32_t owner;
        char path[MaxNameBytes + 5];
        uint32_t size;
        uint32_t pending_size;
        uint32_t writer;
        uint32_t readers;
        bool published;
        uint8_t data[MaxFileBytes];
        uint8_t pending[MaxFileBytes];
    };
    File files_[MaxFiles]{};
    static bool equal(const char* a, const char* b) {
        while (*a && *a == *b) { ++a; ++b; }
        return *a == *b;
    }
    File* find(uint32_t owner, const char* path) {
        for (auto& file : files_)
            if (file.owner && file.owner == owner && equal(file.path, path)) return &file;
        return nullptr;
    }
    File* transaction(uint32_t owner, uint32_t writer) {
        if (!owner || !writer) return nullptr;
        for (auto& file : files_)
            if (file.owner == owner && file.writer == writer) return &file;
        return nullptr;
    }
    static void reset(File& file) {
        for (uint32_t i = 0; i < MaxFileBytes; ++i) {
            file.data[i] = 0;
            file.pending[i] = 0;
        }
        file.owner = file.size = file.pending_size = file.writer = file.readers = 0;
        file.path[0] = 0;
        file.published = false;
    }
public:
    Result begin(uint32_t owner, uint32_t writer, const char* path, bool append) {
        if (!owner || !writer || !valid_path(path)) return Result::InvalidArgument;
        if (transaction(owner, writer)) return Result::Busy;
        auto* file = find(owner, path);
        if (file && (file->writer || file->readers)) return Result::Busy;
        if (!file) {
            uint32_t count = 0;
            File* available = nullptr;
            for (auto& candidate : files_) {
                if (candidate.owner == owner) ++count;
                if (!candidate.owner && !available) available = &candidate;
            }
            if (!available || count >= MaxFilesPerOwner) return Result::CapacityExceeded;
            file = available;
            file->owner = owner;
            uint32_t i = 0;
            do { file->path[i] = path[i]; } while (path[i++]);
        }
        file->writer = writer;
        file->pending_size = append && file->published ? file->size : 0;
        for (uint32_t i = 0; i < file->pending_size; ++i) file->pending[i] = file->data[i];
        return Result::Ok;
    }
    Result write(uint32_t owner, uint32_t writer, const void* data, uint32_t bytes) {
        auto* file = transaction(owner, writer);
        if (!file) return Result::PermissionDenied;
        if (bytes && !data) return Result::InvalidArgument;
        if (bytes > MaxFileBytes - file->pending_size) return Result::CapacityExceeded;
        const auto* source = static_cast<const uint8_t*>(data);
        for (uint32_t i = 0; i < bytes; ++i) file->pending[file->pending_size++] = source[i];
        return Result::Ok;
    }
    Result commit(uint32_t owner, uint32_t writer) {
        auto* file = transaction(owner, writer);
        if (!file) return Result::PermissionDenied;
        for (uint32_t i = 0; i < file->pending_size; ++i) file->data[i] = file->pending[i];
        file->size = file->pending_size;
        file->published = true;
        file->writer = file->pending_size = 0;
        return Result::Ok;
    }
    void abort(uint32_t owner, uint32_t writer) {
        auto* file = transaction(owner, writer);
        if (!file) return;
        if (!file->published) { reset(*file); return; }
        file->writer = file->pending_size = 0;
    }
    Result acquire_reader(uint32_t owner, const char* path) {
        if (!owner || !valid_path(path)) return Result::InvalidArgument;
        auto* file = find(owner, path);
        if (!file || !file->published) return Result::NotFound;
        if (file->writer || file->readers >= 4) return Result::Busy;
        ++file->readers;
        return Result::Ok;
    }
    void release_reader(uint32_t owner, const char* path) {
        if (!owner || !valid_path(path)) return;
        auto* file = find(owner, path);
        if (file && file->readers) --file->readers;
    }
    Result read(uint32_t owner, const char* path, uint32_t offset, void* destination,
                uint32_t capacity, uint32_t& transferred) {
        transferred = 0;
        if (!owner || !valid_path(path) || (capacity && !destination)) return Result::InvalidArgument;
        const auto* file = find(owner, path);
        if (!file || !file->published) return Result::NotFound;
        if (offset >= file->size) return Result::Ok;
        transferred = file->size - offset;
        if (transferred > capacity) transferred = capacity;
        auto* target = static_cast<uint8_t*>(destination);
        for (uint32_t i = 0; i < transferred; ++i) target[i] = file->data[offset + i];
        return Result::Ok;
    }
    void release_owner(uint32_t owner) {
        if (!owner) return;
        for (auto& file : files_) if (file.owner == owner) reset(file);
    }
    uint32_t count(uint32_t owner) const {
        uint32_t result = 0;
        for (const auto& file : files_) if (owner && file.owner == owner) ++result;
        return result;
    }
};

}
#endif
