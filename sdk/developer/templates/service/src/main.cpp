#include <yuanxiangos/syscall.h>

namespace U = YuanxiangOS::UserABI;

// This template requires explicit supervisor authorization to run.
// A Service manifest does not grant listener ownership or management privileges.
extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    if ((cs & 3u) != 3u || U::abi_version() != U::Version) U::exit(1);
    constexpr char marker[] = "[DEVELOPER-SDK] SERVICE RING3 PASS\r\n";
    if (U::write_log(marker, sizeof(marker) - 1u) != sizeof(marker) - 1u) U::exit(2);
    U::exit(0);
}
