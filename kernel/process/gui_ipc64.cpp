#include "gui_ipc.h"
#include "process.h"
#include "user_memory.h"
#include "../window/window_manager.h"
#include "../apps/application_manager.h"

namespace YuanxiangOS {
namespace Process {
namespace {

using namespace UserABI;
using Memory::AddressSpace;

struct Channel {
    uint32_t pid;
    uint64_t wait_generation;
    ApplicationContext context;
    ClientInfo client;
    Event events[EventQueueCapacity];
    uint32_t head, count;
    DrawCommand frame[DrawCommandCapacity];
    uint32_t frame_count;
    uint32_t frame_generation;
    bool draw_pending;
    bool redraw_pending;
    bool title_pending;
    char title[64];
};

Channel channels[MaxProcesses] = {};
// Never reuse an attachment identity, even if the same PID is detached
// and later attached to another window.
uint64_t next_wait_generation=0;
DrawCommand staging[DrawCommandCapacity];

void clear_bytes(void* pointer, uint32_t bytes) {
    auto* p = static_cast<volatile uint8_t*>(pointer);
    for (uint32_t i = 0; i < bytes; ++i) p[i] = 0;
}

Channel* find_channel(uint32_t pid) {
    if (!pid) return nullptr;
    for (uint32_t i = 0; i < MaxProcesses; ++i)
        if (channels[i].pid == pid) return &channels[i];
    return nullptr;
}

bool bounded(int32_t n) { return n >= -8192 && n <= 8192; }
bool dimension(int32_t n) { return n >= 0 && n <= 8192; }

bool valid_text(const char* text, uint32_t capacity) {
    for (uint32_t i = 0; i < capacity; ++i) {
        const uint8_t ch = static_cast<uint8_t>(text[i]);
        if (!ch) return true;
        if (ch < 32u || ch > 126u) return false;
    }
    return false;
}

bool valid_command(const DrawCommand& command) {
    if (!bounded(command.x) || !bounded(command.y) || command.color > 0xFFFFFFu) return false;
    switch (static_cast<DrawOp>(command.op)) {
        case DrawOp::FillRect:
        case DrawOp::DrawRect:
            return dimension(command.width) && dimension(command.height);
        case DrawOp::FillRoundedRect:
            return dimension(command.width) && dimension(command.height) && dimension(command.radius);
        case DrawOp::DrawText:
            return valid_text(command.text, DrawTextCapacity);
        case DrawOp::DrawLine:
            return bounded(command.width) && bounded(command.height);
        default:
            return false;
    }
}

Event make_event(const Channel& c, EventType type) {
    Event result = {};
    result.type = static_cast<uint32_t>(type);
    result.window = c.context.window;
    result.width = c.client.width;
    result.height = c.client.height;
    result.focused = c.client.focused;
    result.window_state = c.client.state;
    result.generation = c.client.generation;
    return result;
}

void mark_draw_pending(Channel& c) {
    c.draw_pending = true;
    if (c.pid) Manager::notify_gui_waiter(c.pid,c.wait_generation);
}
void push_event(Channel& c, const Event& event) {
    c.events[(c.head + c.count) % EventQueueCapacity] = event;
    ++c.count;
    if (c.pid) Manager::notify_gui_waiter(c.pid,c.wait_generation);
}

void recover_overflow(Channel& c) {
    c.head = 0;
    c.count = 0;
    push_event(c, make_event(c, EventType::PointerCancel));
    push_event(c, make_event(c, EventType::Resize));
    push_event(c, make_event(c, c.client.focused ? EventType::FocusGained : EventType::FocusLost));
    mark_draw_pending(c);
}

bool queue_event(Channel& c, const Event& event) {
    if (event.type == static_cast<uint32_t>(EventType::MouseMove) && c.count) {
        auto& last = c.events[(c.head + c.count - 1u) % EventQueueCapacity];
        if (last.type == event.type && last.buttons == event.buttons && last.generation == event.generation) {
            last = event;
            return true;
        }
    }
    if (c.count == EventQueueCapacity) {
        recover_overflow(c);
        return false;
    }
    push_event(c, event);
    return true;
}

bool owned_window(const Channel& c, uint64_t window) {
    return window && c.context.window == window;
}

bool update_snapshot(Channel& c, const WindowInfo& info) {
    if (info.handle != c.context.window || info.owner != c.context.instance ||
        !dimension(info.client_size.width) || !dimension(info.client_size.height)) return false;
    const uint32_t focused = info.focused ? 1u : 0u;
    const uint32_t state = static_cast<uint32_t>(info.state);
    if (c.client.width != info.client_size.width || c.client.height != info.client_size.height ||
        c.client.focused != focused || c.client.state != state) {
        c.client.width = info.client_size.width;
        c.client.height = info.client_size.height;
        c.client.focused = focused;
        c.client.state = state;
        if (++c.client.generation == 0) ++c.client.generation;
        c.frame_count = 0;
        c.frame_generation = 0;
        mark_draw_pending(c);
    }
    return true;
}

}

uint64_t GuiIPC::wait_generation(uint32_t pid) {
    const auto* c=find_channel(pid);
    return c ? c->wait_generation : 0;
}

int32_t GuiIPC::wait_ready(uint32_t pid,uint64_t generation) {
    const auto* c=find_channel(pid);
    if (!c || !generation || c->wait_generation!=generation) return PermissionDenied;
    return (c->count || c->draw_pending) ? 1 : 0;
}

bool GuiIPC::attach(uint32_t pid, const ApplicationContext& context) {
    if (!pid || !context.window || !context.instance || !context.services || find_channel(pid)) return false;
    ProcessInfo process = {};
    if (!Manager::inspect(pid, process) || process.state != State::Ready) return false;
    WindowInfo info = {};
    if (context.services->query_window(context, &info) != Result::Ok || info.owner != context.instance) return false;
    for (uint32_t i = 0; i < MaxProcesses; ++i) {
        if (channels[i].pid && channels[i].context.window == context.window) return false;
    }
    for (uint32_t i = 0; i < MaxProcesses; ++i) {
        auto& c = channels[i];
        if (c.pid) continue;
        if (next_wait_generation==UINT64_MAX) return false;
        clear_bytes(&c, sizeof(c));
        c.pid = pid;
        c.wait_generation=++next_wait_generation;
        c.context = context;
        c.client.window = context.window;
        c.client.generation = 1;
        if (!update_snapshot(c, info)) { clear_bytes(&c, sizeof(c)); return false; }
        mark_draw_pending(c);
        return true;
    }
    return false;
}

bool GuiIPC::owns_application(uint32_t pid, AppId app_id) {
    const auto* channel = find_channel(pid);
    return pid != 0 && channel && channel->context.app_id == app_id &&
           channel->context.window && channel->context.instance;
}

bool GuiIPC::detach(uint32_t pid) {
    auto* c = find_channel(pid);
    if (!c) return false;
    const uint64_t generation=c->wait_generation;
    clear_bytes(c, sizeof(*c));
    Manager::notify_gui_waiter(pid,generation);
    return true;
}

bool GuiIPC::update_client(uint32_t pid, const WindowInfo& info) {
    auto* c = find_channel(pid);
    return c && update_snapshot(*c, info);
}

bool GuiIPC::enqueue(uint32_t pid, const AppEvent& event) {
    auto* c = find_channel(pid);
    if (!c || !owned_window(*c, event.window) ||
        static_cast<uint32_t>(event.type) > static_cast<uint32_t>(AppEventType::MouseWheel)) return false;
    Event wire = make_event(*c, static_cast<EventType>(event.type));
    wire.x = event.x;
    wire.y = event.y;
    wire.key = event.key;
    wire.character = event.character;
    wire.buttons = event.buttons;
    wire.modifiers = event.modifiers;
    wire.action_id = event.action_id;
    return queue_event(*c, wire);
}

bool GuiIPC::request_frame(uint32_t pid) {
    auto* c = find_channel(pid);
    if (!c) return false;
    mark_draw_pending(*c);
    return true;
}

int32_t GuiIPC::syscall(uint32_t pid, const AddressSpace& space, const Registers& regs) {
    auto* c = find_channel(pid);
    if (!c) return PermissionDenied;
    if (regs.rax > UINT32_MAX) return NotImplemented;
    switch (static_cast<Call>(regs.rax)) {
        case Call::WaitEvent:
            return (c->count || c->draw_pending) ? 0 : WouldBlock;
        case Call::ReceiveEvent: {
            if (regs.rcx != sizeof(Event)) return InvalidArgument;
            if (c->count) {
                const Event event = c->events[c->head];
                if (!UserMemory::copy_to_user(space, regs.rbx, &event, sizeof(event))) return BadAddress;
                c->head = (c->head + 1u) % EventQueueCapacity;
                --c->count;
                return 0;
            }
            if (!c->draw_pending) return WouldBlock;
            const Event event = make_event(*c, EventType::Draw);
            if (!UserMemory::copy_to_user(space, regs.rbx, &event, sizeof(event))) return BadAddress;
            c->draw_pending = false;
            return 0;
        }
        case Call::GetClientInfo:
            if (regs.rcx != sizeof(ClientInfo)) return InvalidArgument;
            return UserMemory::copy_to_user(space, regs.rbx, &c->client, sizeof(ClientInfo)) ? 0 : BadAddress;
        case Call::SubmitDrawCommands: {
            if (!owned_window(*c, regs.rbx)) return PermissionDenied;
            if (!regs.rdx || regs.rdx > DrawCommandCapacity) return InvalidArgument;
            const uint32_t count = static_cast<uint32_t>(regs.rdx);
            if (regs.rsi != c->client.generation) return WouldBlock;
            if (!UserMemory::copy_from_user(space, staging, regs.rcx, count * sizeof(DrawCommand))) return BadAddress;
            for (uint32_t i = 0; i < count; ++i)
                if (!valid_command(staging[i])) return InvalidArgument;
            // Commit atomically only after every command has passed validation.
            for (uint32_t i = 0; i < count; ++i) c->frame[i] = staging[i];
            c->frame_count = count;
            c->frame_generation = c->client.generation;
            c->redraw_pending = true;
            return 0;
        }
        case Call::RequestRedraw:
            if (!owned_window(*c, regs.rbx)) return PermissionDenied;
            mark_draw_pending(*c);
            return 0;
        case Call::SetWindowTitle: {
            if (!owned_window(*c, regs.rbx)) return PermissionDenied;
            if (!regs.rdx || regs.rdx > sizeof(c->title) - 1u) return InvalidArgument;
            char buffer[64] = {};
            if (!UserMemory::copy_from_user(space, buffer, regs.rcx, regs.rdx)) return BadAddress;
            if (!valid_text(buffer, sizeof(buffer))) return InvalidArgument;
            for (uint32_t i = 0; i < regs.rdx; ++i) {
                if (!buffer[i]) return InvalidArgument;
            }
            for (uint32_t i = 0; i < sizeof(buffer); ++i) c->title[i] = buffer[i];
            c->title_pending = true;
            return 0;
        }
        default:
            return NotImplemented;
    }
}

void GuiIPC::replay(uint32_t pid, const ApplicationContext& context) {
    const auto* c = find_channel(pid);
    if (!c || c->context.instance != context.instance || c->context.window != context.window ||
        c->context.app_id != context.app_id || c->context.services != context.services ||
        c->frame_generation != c->client.generation) return;
    const auto* services = context.services;
    if (!services) return;
    for (uint32_t i = 0; i < c->frame_count; ++i) {
        const auto& d = c->frame[i];
        const Rect r = {d.x, d.y, d.width, d.height};
        switch (static_cast<DrawOp>(d.op)) {
            case DrawOp::FillRect: services->fill_rect(context, r, d.color); break;
            case DrawOp::DrawRect: services->draw_rect(context, r, d.color); break;
            case DrawOp::FillRoundedRect: services->fill_rounded_rect(context, r, d.radius, d.color); break;
            case DrawOp::DrawText: services->draw_text(context, d.x, d.y, d.text, d.color); break;
            case DrawOp::DrawLine: services->draw_line(context, d.x, d.y, d.width, d.height, d.color); break;
            default: break;
        }
    }
}

void GuiIPC::flush_pending() {
    for (uint32_t i = 0; i < MaxProcesses; ++i) {
        auto& c = channels[i];
        if (!c.pid) continue;
        if (c.title_pending) {
            c.title_pending = false;
            WindowManager::set_title(c.context.window, c.context.instance, c.title);
        }
        if (c.redraw_pending) {
            c.redraw_pending = false;
            c.context.services->invalidate(c.context);
        }
    }
}

bool GuiIPC::self_test() {
    // No GUI initialization or actual drawing is required for protocol tests.
    static Channel test = {};
    clear_bytes(&test, sizeof(test));
    test.context.window = 0x101u;
    test.client.window = test.context.window;
    test.client.width = 398;
    test.client.height = 286;
    test.client.generation = 1;
    test.client.focused = 1;
    if (!owned_window(test, 0x101u) || owned_window(test, 0x102u)) return false;
    // Reject a forged handle whose low 32 bits match an owned window.
    if (owned_window(test, 0x100000101ULL)) return false;
    Event move = make_event(test, EventType::MouseMove);
    move.x = 10;
    if (!queue_event(test, move)) return false;
    move.x = 20;
    if (!queue_event(test, move) || test.count != 1 || test.events[0].x != 20) return false;
    Event down = make_event(test, EventType::MouseDown);
    while (test.count < EventQueueCapacity) {
        if (!queue_event(test, down)) return false;
    }
    if (queue_event(test, down) || test.count != 3 || !test.draw_pending) return false;
    if (test.events[0].type != static_cast<uint32_t>(EventType::PointerCancel)) return false;
    if (test.events[1].type != static_cast<uint32_t>(EventType::Resize)) return false;
    DrawCommand command = {};
    command.op = static_cast<uint32_t>(DrawOp::FillRect);
    command.width = 398;
    command.height = 286;
    if (!valid_command(command)) return false;
    command.x = 0x7FFFFFFF;
    if (valid_command(command)) return false;
    command.x = 0;
    command.width = -1;
    if (valid_command(command)) return false;
    command.width = 398;
    command.op = 999;
    if (valid_command(command)) return false;
    command.op = static_cast<uint32_t>(DrawOp::DrawText);
    if (!valid_command(command)) return false;
    for (uint32_t i = 0; i < DrawTextCapacity; ++i) command.text[i] = 'A';
    if (valid_command(command)) return false;
    command.text[DrawTextCapacity - 1] = 0;
    if (!valid_command(command)) return false;
    command.text[0] = 1;
    if (valid_command(command)) return false;
    Registers regs = {};
    AddressSpace empty = {};
    regs.rax = static_cast<uint32_t>(Call::ReceiveEvent);
    if (syscall(0, empty, regs) != PermissionDenied) return false;
    clear_bytes(&test, sizeof(test));
    return true;
}

}
}
