// Reuse Counter's original UI and interaction implementation.
// All callbacks and service adapters in this translation unit execute in Ring 3.
#define YUANXIANGOS_COUNTER_USER_BUILD 1
#include "../counter/counter.cpp"
#include <yuanxiangos/gui_ipc.h>
#include <yuanxiangos/user_manifest.h>

YUANXIANGOS_USER_MANIFEST static const YuanxiangOS::UserABI::Manifest counter_manifest = {
    YuanxiangOS::UserABI::ManifestMagic,
    YuanxiangOS::UserABI::ManifestVersion,
    sizeof(YuanxiangOS::UserABI::Manifest),
    YuanxiangOS::UserABI::Version,
    4,
    YuanxiangOS::UserABI::ShowInDock | YuanxiangOS::UserABI::ShowInLauncher |
    YuanxiangOS::UserABI::Minimizable | YuanxiangOS::UserABI::Maximizable,
    400, 320, 320, 260,
    "Counter", "Counter",
    YuanxiangOS::UserABI::ApplicationType::Gui,
    YuanxiangOS::UserABI::GuiMode,
    YuanxiangOS::UserABI::LaunchPolicy::SingleInstance,
    0, 0, 0, "counter", {}
};

namespace YuanxiangOS {
namespace {
namespace U = UserABI;

CounterState counter_state = {};
Application application = {&counter_state};
U::ClientInfo client = {};
U::DrawCommand commands[U::DrawCommandCapacity];
uint32_t command_count = 0;
bool frame_invalid = false;
bool needs_draw = true;

Result add_command(U::DrawOp op, Rect r, int32_t radius, uint32_t color, const char* text = nullptr) {
    if (command_count >= U::DrawCommandCapacity) {
        frame_invalid = true;
        return Result::CapacityExceeded;
    }
    auto& command = commands[command_count];
    command.op = static_cast<uint32_t>(op);
    command.x = r.x;
    command.y = r.y;
    command.width = r.width;
    command.height = r.height;
    command.radius = radius;
    command.color = color;
    uint32_t n = 0;
    if (text) {
        while (n < U::DrawTextCapacity - 1u && text[n]) {
            command.text[n] = text[n];
            ++n;
        }
        if (text[n]) {
            frame_invalid = true;
            return Result::InvalidArgument;
        }
    }
    while (n < U::DrawTextCapacity) command.text[n++] = 0;
    ++command_count;
    return Result::Ok;
}

Result local_query(const ApplicationContext&, WindowInfo* out) {
    if (!out) return Result::InvalidArgument;
    *out = {};
    out->handle = client.window;
    out->client_size = {client.width, client.height};
    out->focused = client.focused != 0;
    out->state = static_cast<WindowState>(client.state);
    return Result::Ok;
}

Result local_invalidate(const ApplicationContext&) {
    needs_draw = true;
    return Result::Ok;
}

Result local_fill(const ApplicationContext&, Rect r, uint32_t color) {
    return add_command(U::DrawOp::FillRect, r, 0, color);
}

Result local_outline(const ApplicationContext&, Rect r, uint32_t color) {
    return add_command(U::DrawOp::DrawRect, r, 0, color);
}

Result local_rounded(const ApplicationContext&, Rect r, int32_t radius, uint32_t color) {
    return add_command(U::DrawOp::FillRoundedRect, r, radius, color);
}

Result local_text(const ApplicationContext&, int32_t x, int32_t y, const char* text, uint32_t color) {
    return add_command(U::DrawOp::DrawText, {x, y, 0, 0}, 0, color, text);
}

Result local_line(const ApplicationContext&, int32_t x, int32_t y, int32_t x2, int32_t y2, uint32_t color) {
    return add_command(U::DrawOp::DrawLine, {x, y, x2, y2}, 0, color);
}

Result unsupported_close(const ApplicationContext&) { return Result::Unsupported; }
Result unsupported_system(SystemInfo*) { return Result::Unsupported; }
Result unsupported_list(const ApplicationContext&, const char*, FileInfo*, uint32_t, uint32_t*, bool*) { return Result::Unsupported; }
Result unsupported_stat(const ApplicationContext&, const char*, FileInfo*) { return Result::Unsupported; }
Result unsupported_open(const ApplicationContext&, const char*, FileHandle*) { return Result::Unsupported; }
Result unsupported_read(const ApplicationContext&, FileHandle, void*, uint32_t, uint32_t*) { return Result::Unsupported; }
Result unsupported_close_file(const ApplicationContext&, FileHandle) { return Result::Unsupported; }

// This service table contains only local user-space function addresses.
const AppServices local_services = {
    local_query, unsupported_close, local_invalidate, unsupported_system,
    local_fill, local_outline, local_text, local_rounded, local_line,
    unsupported_list, unsupported_stat, unsupported_open, unsupported_read, unsupported_close_file
};

ApplicationContext context = {CounterAppId, 0, 0, &local_services};

bool visible_client() {
    return client.state == static_cast<uint32_t>(WindowState::Normal) ||
           client.state == static_cast<uint32_t>(WindowState::Maximized);
}

void consume_event(const U::Event& wire) {
    if (wire.window != context.window) return;
    client.width = wire.width;
    client.height = wire.height;
    client.focused = wire.focused;
    client.state = wire.window_state;
    client.generation = wire.generation;
    if (wire.type == static_cast<uint32_t>(U::EventType::Draw)) {
        needs_draw = true;
        return;
    }
    if (wire.type > static_cast<uint32_t>(AppEventType::ContextAction)) return;
    AppEvent event = {};
    event.type = static_cast<AppEventType>(wire.type);
    event.window = wire.window;
    event.x = wire.x;
    event.y = wire.y;
    event.width = wire.width;
    event.height = wire.height;
    event.key = wire.key;
    event.character = wire.character;
    event.buttons = wire.buttons;
    event.modifiers = wire.modifiers;
    event.action_id = wire.action_id;
    // Visual state changes invalidate through the callback. Window snapshot
    // changes such as focus, resize and restore also generate a Draw event.
    on_event(application, context, event);
}

void render_frame() {
    U::ClientInfo latest = {};
    if (U::client_info(latest) != 0 || latest.window != context.window) U::exit(40);
    client = latest;
    if (!visible_client()) { needs_draw = false; return; }
    if (client.width <= 0 || client.height <= 0) { needs_draw = false; return; }
    command_count = 0;
    frame_invalid = false;
    const DrawContext draw = {context.window, {client.width, client.height}, client.focused != 0, false};
    on_draw(application, context, draw);
    if (frame_invalid || !command_count) U::exit(41);
    const int32_t result = U::submit_draw_commands(context.window, client.generation, commands, command_count);
    if (result == U::WouldBlock) { needs_draw = true; return; }
    if (result != 0) U::exit(42);
    needs_draw = false;
}

void log_marker(const char* text, uint32_t length) {
    for (uint32_t attempt = 0; length && attempt < 64; ++attempt) {
        const int32_t n = U::write_log(text, length);
        if (n < 0 || static_cast<uint32_t>(n) > length) U::exit(43);
        text += n;
        length -= static_cast<uint32_t>(n);
        if (length) U::yield();
    }
    if (length) U::exit(44);
}

void verify_ipc() {
    U::ClientInfo scratch = {};
    if (U::client_info(scratch) != 0 || scratch.window != context.window) U::exit(50);
    const uint32_t foreign = context.window ^ 1u;
    if (U::request_redraw(foreign) != U::PermissionDenied) U::exit(51);
    if (U::invoke(U::Call::GetClientInfo, 0x40000000u, sizeof(U::ClientInfo)) != U::BadAddress) U::exit(52);
    if (U::invoke(U::Call::ReceiveEvent, 0x100000u, sizeof(U::Event)) != U::BadAddress) U::exit(53);
    if (U::submit_draw_commands(foreign, client.generation, commands, 1) != U::PermissionDenied) U::exit(54);
    if (U::submit_draw_commands(context.window, client.generation, commands, U::DrawCommandCapacity + 1u) != U::InvalidArgument) U::exit(55);
    if (U::submit_draw_commands(context.window, client.generation - 1u, commands, 1) != U::WouldBlock) U::exit(56);
    commands[0].op = 999;
    if (U::submit_draw_commands(context.window, client.generation, commands, 1) != U::InvalidArgument) U::exit(57);
    // Reject an invalid user buffer even when the window and generation are valid.
    if (U::invoke(U::Call::SubmitDrawCommands, context.window, 0x100000u, 1, client.generation) != U::BadAddress) U::exit(59);
    if (U::invoke(U::Call::SubmitDrawCommands, context.window, 0xFFFFFFFCu, 1, client.generation) != U::BadAddress) U::exit(60);
    if (U::invoke(U::Call::SetWindowTitle, foreign, 0x40000000u, 1) != U::PermissionDenied) U::exit(61);
    if (U::invoke(U::Call::SetWindowTitle, context.window, 0x100000u, 8) != U::BadAddress) U::exit(62);
    if (U::invoke(U::Call::ReceiveEvent, reinterpret_cast<uintptr_t>(&scratch), sizeof(scratch)) != U::InvalidArgument) U::exit(63);
    const char title[] = "Counter";
    if (U::set_window_title(context.window, title, sizeof(title) - 1u) != 0) U::exit(58);
}

} // namespace

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    if ((cs & 3u) != 3u || U::abi_version() != U::Version || !U::pid()) U::exit(30);
    if (U::client_info(client) != 0 || !client.window) U::exit(31);
    context.window = client.window;
    if (on_create(application, context) != Result::Ok || on_start(application, context) != Result::Ok) U::exit(32);
    verify_ipc();
    const char marker[] = "[COUNTER-USER] CPL3 IPC PASS";
    log_marker(marker, sizeof(marker) - 1u);
    for (;;) {
        // Bound the work performed in each iteration.
        for (uint32_t i = 0; i < U::EventQueueCapacity; ++i) {
            U::Event event = {};
            const int32_t result = U::receive_event(event);
            if (result == U::WouldBlock) break;
            if (result != 0) U::exit(33);
            consume_event(event);
        }
        if (needs_draw) render_frame();
#if defined(__x86_64__)
        if (!needs_draw) {
            const int32_t result = U::wait_event();
            if (result == 0) continue;
            if (result != U::NotImplemented) U::exit(34);
        }
#endif
        U::yield();
    }
}

} // namespace YuanxiangOS
