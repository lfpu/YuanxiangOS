#include <graphos/startup_view.h>
#include <graphos/stdio_stream.h>
#include "project_metadata.h"

namespace U = GraphOS::UserABI;
namespace S = U::Stdio;

extern "C" [[noreturn]] __attribute__((section(".text.start")))
void _start(const U::StartupContext* context) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    U::StartupView startup;
    if ((cs & 3u) != 3u || U::abi_version() != U::Version ||
        !startup.bind(context, U::StartupMaxBytes, GraphOSProject::AppId, U::CliMode) ||
        startup.argc() > GraphOSProject::MaxArguments + 1u) U::exit(1);
    constexpr char message[] = "Hello from GraphOS CLI\n";
    const auto result = S::write_all(S::Stdout, message, sizeof(message) - 1, 3000);
    U::exit(result.status == 0 && result.transferred == sizeof(message) - 1 ? 0 : 2);
}
