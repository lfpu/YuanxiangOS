#include <graphos/syscall.h>

using namespace GraphOS::UserABI;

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
