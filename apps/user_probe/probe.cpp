#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(200, "User Probe", Diagnostic, DiagnosticMode);
#include <yuanxiangos/syscall.h>
#include "system_query_test.h"
#include "file_descriptor_test.h"

using namespace YuanxiangOS::UserABI;

// These variables deliberately exercise ELF .data and .bss loading.
static volatile uint32_t initialized_data = 0x13579BDFu;
static volatile uint32_t zero_data[2048];

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    if ((cs & 3u) != 3u) exit(10);
    if (abi_version() != Version) exit(11);
    const uint32_t process_id = pid();
    if (!process_id) exit(12);
    if (initialized_data != 0x13579BDFu) exit(13);
    for (uint32_t i = 0; i < 2048; ++i)
        if (zero_data[i] != 0) exit(14);

    zero_data[0] = process_id;
    zero_data[2047] = process_id ^ 0xAABBCCDDu;
    initialized_data = 0x2468ACE0u;
    const uint32_t before = ticks();
    yield();
    if (pid() != process_id) exit(15);
    if (zero_data[0] != process_id || zero_data[2047] != (process_id ^ 0xAABBCCDDu)) exit(16);
    if (initialized_data != 0x2468ACE0u) exit(17);
    if (static_cast<int32_t>(ticks() - before) < 0) exit(18);

    if (invoke(Call::WriteLog, 0x100000u, 8) != BadAddress) exit(19);
    if (invoke(Call::WriteLog, 0, 8) != BadAddress) exit(20);
    if (invoke(Call::WriteLog, 0xFFFFFFFCu, 8) != BadAddress) exit(21);
    if (invoke(Call::WriteLog, 0xBFFFFFFCu, 8) != BadAddress) exit(22);
    if (invoke(Call::WriteLog, 0x40000000u, MaxLogBytes + 1) != InvalidArgument) exit(23);
    if (invoke(Call::WriteLog, 0x40000000u, 0) != InvalidArgument) exit(24);
    if (invoke(static_cast<Call>(0xFFFFFFFFu)) != NotImplemented) exit(25);

#if defined(__x86_64__)
    static_assert(sizeof(void*) == 8, "Native ELF64 application required");
    if (reinterpret_cast<uintptr_t>(&initialized_data) <= UINT32_MAX) exit(27);
    if (reinterpret_cast<uintptr_t>(&zero_data[0]) <= UINT32_MAX) exit(28);
    if (invoke(Call::WriteLog, 0x0000800000000000ULL, 8) != BadAddress) exit(29);
    if (invoke(Call::WriteLog, UINT64_MAX - 3u, 8) != BadAddress) exit(30);
    if (invoke(Call::WriteLog, reinterpret_cast<uintptr_t>(&initialized_data), 0x100000001ULL) != InvalidArgument) exit(31);
    if (invoke(Call::Exit, 0x100000000ULL) != InvalidArgument) exit(32);
    if (invoke(Call::WriteLog, reinterpret_cast<uintptr_t>(&initialized_data) & UINT32_MAX, 4) != BadAddress) exit(33);
#endif
#if defined(__x86_64__)
    test_system_queries();
    test_file_descriptors();
    // Non-GUI processes must never acquire SSH management privileges.
    const int32_t ssh_status = invoke(Call::SSHServiceStatus, 0, 28);
    if (ssh_status != NotImplemented && ssh_status != PermissionDenied) exit(70);
    const int32_t ssh_start = invoke(Call::SSHServiceControl, 1);
    if (ssh_start != ssh_status) exit(71);
    const int32_t ssh_stop = invoke(Call::SSHServiceControl, 0);
    if (ssh_stop != ssh_status) exit(72);
    const int32_t ssh_config = invoke(Call::SSHGetConfiguration, 0, 104);
    if (ssh_config != ssh_status) exit(73);
    const int32_t service_denied = invoke(Call::ServiceEnumerate, 0, 0, 32);
    if (service_denied != PermissionDenied && service_denied != NotImplemented) exit(75);
    if (invoke(Call::ServiceInspect, 1, 0, 32) != service_denied) exit(76);
    if (invoke(Call::ServiceControl, 1, 1) != service_denied) exit(77);
    if (invoke(Call::ServiceControl, 1, 0) != service_denied) exit(78);
    const char service_marker[] = "[SERVICE-ACCESS] UNAUTHORIZED PROCESS REJECTED";
    if (write_log(service_marker, sizeof(service_marker) - 1) < 0) exit(79);
    const char ssh_marker[] = "[SSH-ACCESS] UNAUTHORIZED PROCESS REJECTED";
    if (write_log(ssh_marker, sizeof(ssh_marker) - 1) < 0) exit(74);
#endif
#if defined(__x86_64__)
    // Exercise the actual user log syscall with non-printable bytes.
    const char log_sample[] = "[LOGGING-PROBE] A\n\r\t\x1b\x7f" "Z";
    uint32_t log_sent = 0;
    while (log_sent < sizeof(log_sample) - 1u) {
        const uint32_t remaining = sizeof(log_sample) - 1u - log_sent;
        const int32_t count = write_log(log_sample + log_sent, remaining);
        if (count < 0 || static_cast<uint32_t>(count) > remaining) exit(80);
        log_sent += static_cast<uint32_t>(count);
        if (log_sent < sizeof(log_sample) - 1u) yield();
    }
#endif
    const char marker[] = "[USER-PROBE] CPL3 ABI DATA BSS SYSCALL PASS";
    uint32_t sent = 0;
    while (sent < sizeof(marker) - 1u) {
        const int32_t count = write_log(marker + sent, sizeof(marker) - 1u - sent);
        if (count < 0 || static_cast<uint32_t>(count) > sizeof(marker) - 1u - sent) exit(26);
        sent += static_cast<uint32_t>(count);
        if (sent < sizeof(marker) - 1u) yield();
    }
    exit(0);
}
