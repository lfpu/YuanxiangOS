#include <yuanxiangos/startup_view.h>
#include <yuanxiangos/stdio_stream.h>
#include "project_metadata.h"

namespace U = YuanxiangOS::UserABI;
namespace S = U::Stdio;

extern "C" [[noreturn]] __attribute__((section(".text.start")))
void _start(const U::StartupContext* context) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    U::StartupView startup;
    if ((cs & 3u) != 3u || U::abi_version() != U::Version ||
        !startup.bind(context, U::StartupMaxBytes, YuanxiangOSProject::AppId, U::CliMode) ||
        startup.argc() > YuanxiangOSProject::MaxArguments + 1u) U::exit(1);
    constexpr char message[] = "Hello from YuanxiangOS CLI\n";
    const auto result = S::write_all(S::Stdout, message, sizeof(message) - 1, 3000);
    U::exit(result.status == 0 && result.transferred == sizeof(message) - 1 ? 0 : 2);
}
