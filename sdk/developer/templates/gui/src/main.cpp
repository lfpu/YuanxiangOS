#include <yuanxiangos/user_gui.h>

namespace U = YuanxiangOS::UserABI;
namespace G = YuanxiangOS::UserGUI;

namespace {
G::Canvas canvas;

bool start(const U::ClientInfo& client) {
    constexpr char marker[] = "[DEVELOPER-SDK] GUI RING3 PASS\r\n";
    return client.window && G::log(marker, sizeof(marker) - 1u);
}

bool event(const U::Event&) { return false; }

void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0xF5F5F7u);
    c.text(24, 24, "Hello from YuanxiangOS", 0x202124u);
    c.text(24, 54, "Native Developer SDK", 0x397BD9u);
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    const G::Callbacks callbacks = {start, event, draw};
    G::run(callbacks, canvas);
}
