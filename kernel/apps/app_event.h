#ifndef YUANXIANGOS_APP_EVENT_H
#define YUANXIANGOS_APP_EVENT_H

#include "application.h"

namespace YuanxiangOS {

enum class AppEventType : uint16_t {
    KeyDown, KeyUp, TextInput,
    MouseMove, MouseDown, MouseUp, PointerCancel,
    FocusGained, FocusLost, Resize,
    Minimized, Restored, Maximized,
    CloseRequest, ContextAction, MouseWheel
};

struct AppEvent {
    AppEventType type;
    WindowHandle window;
    int32_t x, y;
    int32_t width, height;
    uint32_t key;
    uint32_t character;
    uint32_t buttons;
    uint32_t modifiers;
    uint32_t action_id;
};

} // namespace YuanxiangOS

#endif
