#ifndef GRAPHOS_COUNTER_H
#define GRAPHOS_COUNTER_H

#include "../application.h"

namespace GraphOS {

constexpr AppId CounterAppId = 4;

enum class CounterButton : uint8_t {
    None, Decrease, Increase, Reset
};

struct CounterState {
    int32_t value;
    CounterButton hovered;
    CounterButton pressed;
    WindowHandle pressed_window;
};

Result register_counter_app();

} // namespace GraphOS

#endif
