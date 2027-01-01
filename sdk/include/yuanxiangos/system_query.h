#ifndef YUANXIANGOS_SYSTEM_QUERY_H
#define YUANXIANGOS_SYSTEM_QUERY_H
#include "syscall.h"

namespace YuanxiangOS::UserABI::SystemQuery {
constexpr uint32_t PathCapacity = 128;
constexpr uint32_t NameCapacity = 32;
constexpr uint32_t ReadCapacity = 512;
constexpr uint32_t ProcessCapacity = 16;
constexpr int32_t NotFound = -2;
constexpr int32_t NotDirectory = -20;
constexpr int32_t IsDirectory = -21;

struct MemoryInfo {
    uint32_t total_pages;
    uint32_t free_pages;
    uint32_t reserved_pages;
    uint32_t allocated_pages;
    uint32_t page_bytes;
};
struct ProcessEntry {
    uint32_t pid;
    uint32_t state;
    uint32_t cpu_ticks;
};
struct ProcessList {
    uint32_t count;
    ProcessEntry entries[ProcessCapacity];
};
struct FileEntry {
    char name[NameCapacity];
    uint32_t size;
    uint32_t directory;
};
static_assert(sizeof(MemoryInfo) == 20, "Memory query ABI");
static_assert(sizeof(ProcessEntry) == 12, "Process entry ABI");
static_assert(sizeof(ProcessList) == 196, "Process query ABI");
static_assert(sizeof(FileEntry) == 40, "File entry ABI");

#if defined(__x86_64__)
inline int32_t memory(MemoryInfo& out) {
    return invoke(static_cast<Call>(44), reinterpret_cast<uintptr_t>(&out), sizeof(out));
}
inline int32_t processes(ProcessList& out) {
    return invoke(static_cast<Call>(45), reinterpret_cast<uintptr_t>(&out), sizeof(out));
}
inline int32_t stat(const char (&path)[PathCapacity], FileEntry& out) {
    return invoke(static_cast<Call>(46), reinterpret_cast<uintptr_t>(path), sizeof(path), reinterpret_cast<uintptr_t>(&out), sizeof(out));
}
// Returns 1 for an entry, 0 at end of directory, or a negative error.
inline int32_t list(const char (&path)[PathCapacity], uint32_t index, FileEntry& out) {
    return invoke(static_cast<Call>(47), reinterpret_cast<uintptr_t>(path), sizeof(path), index, reinterpret_cast<uintptr_t>(&out), sizeof(out));
}
// Stateless bounded read. Returns bytes copied, zero at EOF, or a negative error.
inline int32_t read(const char (&path)[PathCapacity], uint32_t offset, void* out, uint32_t bytes) {
    return invoke(static_cast<Call>(48), reinterpret_cast<uintptr_t>(path), sizeof(path), offset, reinterpret_cast<uintptr_t>(out), bytes);
}
#endif
}
#endif
