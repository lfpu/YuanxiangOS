#ifndef YUANXIANGOS_GUI_IPC_H
#define YUANXIANGOS_GUI_IPC_H

#include <stdint.h>
#include "syscall.h"

namespace YuanxiangOS {
namespace UserABI {

constexpr uint32_t EventQueueCapacity = 64;
constexpr uint32_t DrawCommandCapacity = 64;
constexpr uint32_t DrawTextCapacity = 64;
constexpr uint32_t MaxClientDimension = 8192;

enum class EventType : uint32_t {
    KeyDown = 0, KeyUp = 1, TextInput = 2,
    MouseMove = 3, MouseDown = 4, MouseUp = 5, PointerCancel = 6,
    FocusGained = 7, FocusLost = 8, Resize = 9,
    Minimized = 10, Restored = 11, Maximized = 12,
    CloseRequest = 13, ContextAction = 14,
    // MouseWheel: key carries signed direction (1 up, 0 down), action_id carries detent count.
    MouseWheel = 15,
    Draw = 0x100
};

// Fixed-width wire structures: no pointers, native bools or kernel objects.
struct Event {
    uint32_t type;
    uint32_t window;
    int32_t x, y;
    int32_t width, height;
    uint32_t key;
    uint32_t character;
    uint32_t buttons;
    uint32_t modifiers;
    uint32_t action_id;
    uint32_t focused;
    uint32_t window_state;
    uint32_t generation;
};

struct ClientInfo {
    uint32_t window;
    int32_t width, height;
    uint32_t focused;
    uint32_t state;
    uint32_t generation;
};

enum class DrawOp : uint32_t {
    FillRect = 1,
    DrawRect = 2,
    FillRoundedRect = 3,
    DrawText = 4,
    DrawLine = 5
};

struct DrawCommand {
    uint32_t op;
    int32_t x, y;
    int32_t width, height;
    int32_t radius;
    uint32_t color;
    char text[DrawTextCapacity];
};

static_assert(sizeof(Event) == 56, "Event wire ABI");
static_assert(sizeof(ClientInfo) == 24, "ClientInfo wire ABI");
static_assert(sizeof(DrawCommand) == 92, "DrawCommand wire ABI");

inline int32_t receive_event(Event& event) {
    return invoke(Call::ReceiveEvent, reinterpret_cast<uintptr_t>(&event), sizeof(Event));
}

// Wait until receive_event can make progress. Does not consume an event.
inline int32_t wait_event() { return invoke(Call::WaitEvent); }
inline int32_t client_info(ClientInfo& info) {
    return invoke(Call::GetClientInfo, reinterpret_cast<uintptr_t>(&info), sizeof(ClientInfo));
}

inline int32_t submit_draw_commands(uint32_t window, uint32_t generation,
                                    const DrawCommand* commands, uint32_t count) {
    return invoke(Call::SubmitDrawCommands, window, reinterpret_cast<uintptr_t>(commands), count, generation);
}

inline int32_t request_redraw(uint32_t window) {
    return invoke(Call::RequestRedraw, window);
}

inline int32_t set_window_title(uint32_t window, const char* title, uint32_t bytes) {
    return invoke(Call::SetWindowTitle, window, reinterpret_cast<uintptr_t>(title), bytes);
}

}
}

#endif
