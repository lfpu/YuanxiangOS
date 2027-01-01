#ifndef YUANXIANGOS_FILE_DESCRIPTOR_TEST_H
#define YUANXIANGOS_FILE_DESCRIPTOR_TEST_H

#include <yuanxiangos/file_descriptor.h>
#include <yuanxiangos/system_query.h>

#if defined(__x86_64__)
inline void test_file_descriptors() {
    using namespace YuanxiangOS::UserABI;
    namespace F = YuanxiangOS::UserABI::FileDescriptor;
    namespace Q = YuanxiangOS::UserABI::SystemQuery;
    char path[F::PathCapacity] = "/README.TXT";
    char directory[F::PathCapacity] = "/Documents";
    char missing[F::PathCapacity] = "/NO_SUCH_FILE";
    char data[F::ReadCapacity]{};
    const int32_t first = F::open(path);
    // Standalone legacy process probe intentionally lacks this extension.
    if (first == NotImplemented) return;
    if (first <= 0) exit(100);
    const int32_t second = F::open(path);
    if (second <= 0 || second == first) exit(101);
    if (F::open(directory) != F::IsDirectory) exit(102);
    if (F::open(missing) != F::NotFound) exit(103);
    if (invoke(Call::FileDescriptorOpen, 0, sizeof(path)) != BadAddress) exit(104);
    if (invoke(Call::FileDescriptorOpen, reinterpret_cast<uintptr_t>(path), sizeof(path), 1) != InvalidArgument) exit(105);
    if (invoke(Call::FileDescriptorOpen, reinterpret_cast<uintptr_t>(path), sizeof(path) - 1) != InvalidArgument) exit(106);
    if (F::read(first, nullptr, 7) != BadAddress) exit(107);
    if (F::read(first, data, 7) != 7) exit(108);
    const char expected[] = "YuanxiangOS";
    for (uint32_t i = 0; i < 7; ++i) if (data[i] != expected[i]) exit(109);
    yield();
    if (F::read(second, data, 7) != 7) exit(110);
    for (uint32_t i = 0; i < 7; ++i) if (data[i] != expected[i]) exit(111);
    if (F::seek(first, 0) != 0) exit(112);
    if (F::read(first, reinterpret_cast<void*>(0x100000u), 7) != BadAddress) exit(113);
    if (F::read(first, data, 7) != 7) exit(114);
    for (uint32_t i = 0; i < 7; ++i) if (data[i] != expected[i]) exit(115);
    Q::FileEntry info{};
    if (Q::stat(path, info) != 0 || !info.size) exit(116);
    if (F::seek(first, info.size - 1) != 0) exit(117);
    if (F::read(first, data, sizeof(data)) != 1) exit(118);
    if (F::read(first, data, sizeof(data)) != 0) exit(119);
    if (F::seek(first, uint64_t(info.size) + 1) != InvalidArgument) exit(120);
    if (F::seek(first, UINT64_MAX) != InvalidArgument) exit(121);
    if (F::read(second, data, sizeof(data) + 1) != InvalidArgument) exit(122);
    if (F::read(second, data, 0) != InvalidArgument) exit(123);
    if (invoke(Call::FileDescriptorRead, uint64_t(first) | 0x100000000ULL, reinterpret_cast<uintptr_t>(data), 1) != F::InvalidDescriptor) exit(124);
    if (F::close(first) != 0 || F::close(first) != F::InvalidDescriptor) exit(125);
    if (F::read(first, data, 1) != F::InvalidDescriptor) exit(126);
    if (F::seek(first, 0) != F::InvalidDescriptor) exit(127);

    const int32_t replacement = F::open(path);
    if (replacement <= 0 || replacement == first || replacement == second) exit(128);
    if (F::close(replacement) != 0 || F::close(second) != 0) exit(129);
    uint32_t handles[F::MaxFiles]{};
    for (uint32_t i = 0; i < F::MaxFiles; ++i) {
        const int32_t handle = F::open(path);
        if (handle <= 0) exit(130);
        handles[i] = static_cast<uint32_t>(handle);
    }
    if (F::open(path) != F::TooManyFiles) exit(131);
    if (F::close(handles[0]) != 0) exit(132);
    const int32_t reused = F::open(path);
    if (reused <= 0 || static_cast<uint32_t>(reused) == handles[0]) exit(133);
    if (F::close(reused) != 0) exit(134);
    for (uint32_t i = 1; i < F::MaxFiles - 2; ++i)
        if (F::close(handles[i]) != 0) exit(135);
    // Deliberately retain two descriptors for kernel process-reap validation.
    const char marker[] = "[FILE-DESCRIPTOR] CPL3 VALIDATION PASS";
    uint32_t sent = 0;
    while (sent < sizeof(marker) - 1) {
        const int32_t n = write_log(marker + sent, sizeof(marker) - 1 - sent);
        if (n < 0 || static_cast<uint32_t>(n) > sizeof(marker) - 1 - sent) exit(136);
        sent += static_cast<uint32_t>(n);
        if (sent < sizeof(marker) - 1) yield();
    }
}
#endif
#endif
