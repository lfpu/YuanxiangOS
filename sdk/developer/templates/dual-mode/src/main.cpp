#include <yuanxiangos/user_gui.h>
#include <yuanxiangos/startup_view.h>
#include <yuanxiangos/stdio_stream.h>
#include "project_metadata.h"

namespace U = YuanxiangOS::UserABI;
namespace G = YuanxiangOS::UserGUI;
namespace S = U::Stdio;

namespace {
G::Canvas canvas;
bool start(const U::ClientInfo& client) {
    constexpr char marker[] = "[DEVELOPER-SDK] DUAL GUI PASS\r\n";
    return client.window && G::log(marker, sizeof(marker) - 1u);
}
bool event(const U::Event&) { return false; }
void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0xF5F5F7u);
    c.text(24, 24, "YuanxiangOS DualMode", 0x202124u);
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start")))
void _start(const U::StartupContext* context) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    U::StartupView startup;
    if ((cs & 3u) != 3u || U::abi_version() != U::Version ||
        !startup.bind(context, U::StartupMaxBytes, YuanxiangOSProject::AppId, U::GuiMode | U::CliMode) ||
        startup.argc() > YuanxiangOSProject::MaxArguments + 1u) U::exit(1);
    if (context->execution_mode == U::GuiMode) {
        const G::Callbacks callbacks = {start, event, draw};
        G::run(callbacks, canvas);
    }
    if (context->execution_mode != U::CliMode) U::exit(2);
    constexpr char message[] = "[DEVELOPER-SDK] DUAL CLI PASS\n";
    const auto result = S::write_all(S::Stdout, message, sizeof(message) - 1, 3000);
    U::exit(result.status == 0 && result.transferred == sizeof(message) - 1 ? 0 : 3);
}
