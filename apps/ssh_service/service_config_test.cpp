#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(208, "SSH Service Config Test", Diagnostic, DiagnosticMode);
#include <yuanxiangos/ssh.h>
#include <yuanxiangos/network.h>

namespace U = YuanxiangOS::UserABI;
namespace S = YuanxiangOS::UserABI::SSH;
namespace N = YuanxiangOS::UserABI::Network;

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    S::Configuration config = {};
    if (S::get_configuration(config) != U::PermissionDenied) U::exit(230);
    const int32_t handle = N::open();
    if (handle <= 0) U::exit(231);
    if (N::listen(static_cast<uint32_t>(handle), 2222) != U::PermissionDenied) U::exit(232);
    if (N::listen(static_cast<uint32_t>(handle), 22) != U::PermissionDenied) U::exit(233);
    N::close(static_cast<uint32_t>(handle));
    const char marker[] = "[SSH-SERVICE] UNPROVISIONED STARTUP DENIED";
    U::write_log(marker, sizeof(marker) - 1);
    U::exit(0);
}
