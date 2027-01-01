#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(207, "SSH Config Probe", Diagnostic, DiagnosticMode);
#include <yuanxiangos/ssh.h>

namespace U = YuanxiangOS::UserABI;
namespace S = YuanxiangOS::UserABI::SSH;

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    S::Configuration config = {};
    if (U::invoke(U::Call::SSHGetConfiguration, reinterpret_cast<uintptr_t>(&config), sizeof(config) - 1) != U::InvalidArgument) U::exit(210);
    const int32_t denied = U::invoke(U::Call::SSHGetConfiguration, 0x100000u, sizeof(config));
    if (denied == U::PermissionDenied) {
        // Unprivileged instance must never obtain the fixture configuration.
        if (S::get_configuration(config) != U::PermissionDenied) U::exit(211);
        const char marker[] = "[SSH-CONFIG-PROBE] UNAUTHORIZED DENIED";
        U::write_log(marker, sizeof(marker) - 1);
        U::exit(0);
    }
    if (denied != U::BadAddress) U::exit(212);
    // A failed copy must not consume the authorized configuration.
    if (U::invoke(U::Call::SSHGetConfiguration, 0, sizeof(config)) != U::BadAddress) U::exit(213);
    if (S::get_configuration(config) != 0) U::exit(214);
    if (config.version != S::ConfigurationVersion || config.port != 2222 || config.authorized_key[0] != 1 || config.host_seed[0] != 2 || config.host_public[0] != 3) U::exit(215);
    volatile uint8_t* clear = reinterpret_cast<volatile uint8_t*>(&config);
    for (uint32_t i = 0; i != sizeof(config); ++i) clear[i] = 0;
    if (S::get_configuration(config) != U::PermissionDenied) U::exit(216);
    const char marker[] = "[SSH-CONFIG-PROBE] AUTHORIZED COPY ONE-SHOT PASS";
    U::write_log(marker, sizeof(marker) - 1);
    U::exit(0);
}
