#include <yuanxiangos/user_gui.h>
#include <yuanxiangos/startup_view.h>
#include <yuanxiangos/stdio_stream.h>

namespace U = YuanxiangOS::UserABI;
namespace G = YuanxiangOS::UserGUI;
namespace S = U::Stdio;

YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    302, U::ShowInLauncher | U::Minimizable,
    360, 260, 280, 220, "Dual Mode Probe", "Dual Mode Probe",
    U::ApplicationType::DualMode, U::GuiMode | U::CliMode,
    U::LaunchPolicy::SingleInstance, 1, 1, 0, "dual-probe", {"dual"}
};

namespace {
G::Canvas canvas;

bool start(const U::ClientInfo& client) {
    const char marker[] = "[DUALMODE] GUI STARTUP PASS\r\n";
    return client.window && G::log(marker, sizeof(marker) - 1);
}

bool event(const U::Event&) { return false; }

void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0xF5F5F7u);
    c.text(24, 24, "DualMode GUI", 0x202124u);
    c.text(24, 54, "StartupContext V1", 0x397BD9u);
}

bool write_all(const char* data, uint32_t bytes) {
    const auto result = S::write_all(S::Stdout, data, bytes, 3000);
    return result.status == 0 && result.transferred == bytes;
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start(const U::StartupContext* context) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    U::StartupView startup;
    if ((cs & 3u) != 3u || U::abi_version() != U::Version ||
        !startup.bind(context, U::StartupMaxBytes, manifest.app_id, manifest.execution_modes) ||
        context->context_handle || startup.argc() > manifest.max_arguments + 1) U::exit(1);
    if (context->execution_mode == U::GuiMode) {
        if (context->argc != 1 || context->stdin_handle || context->stdout_handle || context->stderr_handle) U::exit(4);
        const G::Callbacks callbacks = {start, event, draw};
        G::run(callbacks, canvas);
    }
    if (context->execution_mode != U::CliMode || context->stdin_handle != S::Stdin ||
        context->stdout_handle != S::Stdout || context->stderr_handle != S::Stderr) U::exit(5);
    U::ClientInfo client{};
    if (U::client_info(client) == 0) U::exit(6);
    const char marker[] = "DUALMODE CLI PASS\n";
    if (!write_all(marker, sizeof(marker) - 1)) U::exit(7);
    if (context->argc == 2) {
        const char* argument = startup.argument(1);
        if (!argument) U::exit(8);
        uint32_t length = 0;
        while (argument[length]) ++length;
        if (!write_all(argument, length) || !write_all("\n", 1)) U::exit(9);
    }
    U::exit(0);
}
