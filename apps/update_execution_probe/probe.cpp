#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(209, "Update Execution Probe", Diagnostic, DiagnosticMode);
#include <yuanxiangos/syscall.h>

namespace U = YuanxiangOS::UserABI;

#if defined(YUANXIANGOS_UPDATE_RECOVERY_PROBE)
constexpr char Marker[] = "[UPDATE-EXECUTION] RECOVERY CPL3 EXECUTED\r\n";
constexpr uint32_t HealthCode = 0x7403;
#elif defined(YUANXIANGOS_UPDATE_CONFIRMED_PROBE)
constexpr char Marker[] = "[UPDATE-EXECUTION] CONFIRMED CPL3 EXECUTED\r\n";
constexpr uint32_t HealthCode = 0x7401;
#else
constexpr char Marker[] = "[UPDATE-EXECUTION] CANDIDATE CPL3 EXECUTED\r\n";
constexpr uint32_t HealthCode = 0x7402;
#endif

// Disposable signed execution probe. No elevated capabilities, storage
// writes, network listeners, update confirmation or reboot authority.
extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    uint16_t cs = 0;
    asm volatile("mov %%cs, %0" : "=r"(cs));
    if ((cs & 3u) != 3u) U::exit(1);
    U::write_log(Marker, sizeof(Marker) - 1);
    U::exit(HealthCode);
}
