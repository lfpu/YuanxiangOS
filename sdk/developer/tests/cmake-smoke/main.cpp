#include <yuanxiangos/user_manifest.h>
#include <yuanxiangos/startup_view.h>
#include <yuanxiangos/stdio_stream.h>

namespace U = YuanxiangOS::UserABI;
namespace S = U::Stdio;

YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    10001, 0, 0, 0, 0, 0, "Native Smoke", "",
    U::ApplicationType::Cli, U::CliMode,
    U::LaunchPolicy::MultipleInstances, 0, 0, 0, "native-smoke", {}
};

extern "C" [[noreturn]] __attribute__((section(".text.start")))
void _start(const U::StartupContext* context) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    U::StartupView startup;
    if ((cs & 3u) != 3u || U::abi_version() != U::Version ||
        !startup.bind(context, U::StartupMaxBytes, manifest.app_id, U::CliMode) ||
        startup.argc() != 1) {
        U::exit(1);
    }
    constexpr char message[] = "[NATIVE-SDK] CLI RING3 PASS\n";
    const auto result = S::write_all(S::Stdout, message, sizeof(message) - 1, 3000);
    U::exit(result.status == 0 && result.transferred == sizeof(message) - 1 ? 0 : 2);
}
