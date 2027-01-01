#ifndef YUANXIANGOS_SYSTEM_QUERY_TEST_H
#define YUANXIANGOS_SYSTEM_QUERY_TEST_H
#include <yuanxiangos/system_query.h>

#if defined(__x86_64__)
inline void test_system_queries() {
    using namespace YuanxiangOS::UserABI;
    namespace Q = YuanxiangOS::UserABI::SystemQuery;
    Q::MemoryInfo memory = {};
    if (Q::memory(memory) != 0) exit(40);
    if (memory.page_bytes != 4096 || !memory.total_pages || memory.free_pages > memory.total_pages) exit(41);
    if (invoke(Call::QueryMemory, 0, sizeof(memory)) != BadAddress) exit(42);
    if (invoke(Call::QueryMemory, reinterpret_cast<uintptr_t>(&memory), sizeof(memory) - 1) != InvalidArgument) exit(43);
    Q::ProcessList processes = {};
    if (Q::processes(processes) != 0 || processes.count > Q::ProcessCapacity) exit(44);
    bool found = false;
    for (unsigned i = 0; i < processes.count; ++i) if (processes.entries[i].pid == pid()) found = true;
    if (!found) exit(45);
    if (invoke(Call::QueryProcesses, 0, sizeof(processes)) != BadAddress) exit(46);
    if (invoke(Call::QueryProcesses, reinterpret_cast<uintptr_t>(&processes), sizeof(processes) + 1) != InvalidArgument) exit(47);
    char root[Q::PathCapacity] = "/";
    char file[Q::PathCapacity] = "/README.TXT";
    char missing[Q::PathCapacity] = "/NO_SUCH_FILE";
    Q::FileEntry entry = {};
    if (Q::stat(root, entry) != 0 || !entry.directory) exit(48);
    if (Q::stat(file, entry) != 0 || entry.directory || !entry.size) exit(49);
    const uint32_t file_size = entry.size;
    if (Q::stat(missing, entry) != Q::NotFound) exit(50);
    if (Q::list(root, 0, entry) != 1) exit(51);
    if (Q::list(root, UINT32_MAX, entry) != 0) exit(52);
    if (Q::list(file, 0, entry) != Q::NotDirectory) exit(53);
    if (invoke(Call::FileStat, 0, sizeof(root), reinterpret_cast<uintptr_t>(&entry), sizeof(entry)) != BadAddress) exit(54);
    if (invoke(Call::FileStat, reinterpret_cast<uintptr_t>(root), sizeof(root), 0, sizeof(entry)) != BadAddress) exit(55);
    char unterminated[Q::PathCapacity];
    for (unsigned i = 0; i < sizeof(unterminated); ++i) unterminated[i] = '/';
    if (Q::stat(unterminated, entry) != InvalidArgument) exit(56);
    char data[Q::ReadCapacity] = {};
    if (Q::read(file, 0, data, 7) != 7) exit(57);
    const char expected[] = "YuanxiangOS";
    for (unsigned i = 0; i < 7; ++i) if (data[i] != expected[i]) exit(58);
    if (Q::read(file, file_size, data, sizeof(data)) != 0) exit(59);
    if (Q::read(file, file_size - 1, data, sizeof(data)) != 1) exit(60);
    if (Q::read(root, 0, data, sizeof(data)) != Q::IsDirectory) exit(61);
    if (Q::read(file, 0, data, Q::ReadCapacity + 1) != InvalidArgument) exit(62);
    if (Q::read(file, 0, nullptr, 8) != BadAddress) exit(63);
    if (invoke(Call::FileRead, reinterpret_cast<uintptr_t>(file), sizeof(file), 0x100000000ULL, reinterpret_cast<uintptr_t>(data), 8) != InvalidArgument) exit(64);
    const char marker[] = "[SYSTEM-QUERY] CPL3 VALIDATION PASS";
    unsigned sent = 0;
    while (sent < sizeof(marker) - 1) {
        const int32_t n = write_log(marker + sent, sizeof(marker) - 1 - sent);
        if (n < 0 || static_cast<unsigned>(n) > sizeof(marker) - 1 - sent) exit(65);
        sent += static_cast<unsigned>(n);
        if (sent < sizeof(marker) - 1) yield();
    }
}
#endif
#endif
