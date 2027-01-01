#include <yuanxiangos/system_brand.h>
#include <yuanxiangos/user_gui.h>

namespace U = YuanxiangOS::UserABI;
namespace G = YuanxiangOS::UserGUI;

YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    5, U::ShowInDock | U::ShowInLauncher | U::Minimizable | U::Maximizable,
    360, 260, 280, 220, "Colors", "Color Demo",
    U::ApplicationType::Gui, U::GuiMode, U::LaunchPolicy::SingleInstance,
    0, 1, 0, "colors", {"color-demo"}
};

namespace {
G::Canvas canvas;
uint32_t selected = 0;
bool pressed = false;
constexpr uint32_t colors[] = {0xE05252u, 0x369C70u, 0x397BD9u};

bool start(const U::ClientInfo& client) {
    const char marker[] = "[COLORS] CPL3 START PASS\r\n";
    return client.window && G::log(marker, sizeof(marker) - 1u);
}

bool event(const U::Event& e) {
    const auto type = static_cast<U::EventType>(e.type);
    const bool inside = G::contains(e.x, e.y, 24, 140, 160, 38);
    if (type == U::EventType::MouseDown && (e.buttons & 1u)) {
        pressed = inside;
        return pressed;
    }
    if (type == U::EventType::MouseUp) {
        const bool was_pressed = pressed;
        pressed = false;
        if (was_pressed && inside) {
            selected = (selected + 1u) % 3u;
            const char marker[] = "[COLORS] CLICK PASS\r\n";
            if (!G::log(marker, sizeof(marker) - 1u)) U::exit(110);
        }
        return was_pressed;
    }
    if (type == U::EventType::PointerCancel || type == U::EventType::FocusLost) {
        const bool changed = pressed;
        pressed = false;
        return changed;
    }
    return false;
}

void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0xF5F5F7u);
    c.text(24, 18, YUANXIANGOS_PRODUCT_NAME " SDK Color Demo", 0x202124u);
    c.rounded_rect(24, 46, client.width - 48, 76, 10, colors[selected]);
    c.rounded_rect(24, 140, 160, 38, 8, pressed ? 0x204B90u : 0x397BD9u);
    c.text(40, 151, "Change color", 0xFFFFFFu);
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    const G::Callbacks callbacks = {start, event, draw};
    G::run(callbacks, canvas);
}
