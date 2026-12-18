#ifndef GRAPHOS_COUNTER_H
#define GRAPHOS_COUNTER_H

#include <graphos/application.h>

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

// Independent application entry is defined in counter.cpp.

} // namespace GraphOS

#endif
