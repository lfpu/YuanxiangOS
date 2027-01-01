#ifndef YUANXIANGOS_COUNTER_H
#define YUANXIANGOS_COUNTER_H

#include "../application.h"

namespace YuanxiangOS {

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

} // namespace YuanxiangOS

#endif
