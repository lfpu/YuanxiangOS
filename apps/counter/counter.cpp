#include "counter.h"
#include <yuanxiangos/compatibility_v1.h>

namespace YuanxiangOS {
namespace {

constexpr uint32_t Background = 0xF5F5F7;
constexpr uint32_t Foreground = 0x252529;
constexpr uint32_t Border = 0xD8D8DD;
constexpr uint32_t White = 0xFFFFFF;
constexpr uint32_t Secondary = 0xEFEFF1;
constexpr uint32_t Muted = 0x777780;
constexpr uint32_t Disabled = 0xA0A0A8;
constexpr int32_t MaxValue = 2147483647;
constexpr int32_t MinValue = -2147483647 - 1;

struct Layout {
    Rect heading;
    Rect card;
    Rect decrease;
    Rect increase;
    Rect reset;
    bool narrow;
    bool interactive;
};

int32_t minv(int32_t a, int32_t b) { return a < b ? a : b; }

bool contains(Rect r, int32_t x, int32_t y) {
    return r.width > 0 && r.height > 0 && x >= r.x && y >= r.y &&
           x < r.x + r.width && y < r.y + r.height;
}

bool fits(Rect r, Size s) {
    return r.width > 0 && r.height > 0 && r.x >= 0 && r.y >= 0 &&
           r.width <= s.width - r.x && r.height <= s.height - r.y;
}

Layout make_layout(Size size) {
    Layout l = {};
    const int32_t w = size.width;
    const int32_t h = size.height;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return l;

    if (w >= 252 && h >= 250) {
        const int32_t top = (h - 242) / 2;
        l.heading = {0, top + 8, w, 20};
        l.card = {24, top + 40, w - 48, 92};
        l.decrease = {(w - 204) / 2, top + 150, 96, 38};
        l.increase = {l.decrease.x + 108, l.decrease.y, 96, 38};
        l.reset = {(w - 120) / 2, top + 200, 120, 32};
    } else if (w >= 220 && h >= 160) {
        const int32_t top = (h - 138) / 2;
        const int32_t bw = minv(96, (w - 36) / 2);
        const int32_t rw = minv(120, w - 16);
        l.card = {8, top + 8, w - 16, 52};
        l.decrease = {(w - 2 * bw - 8) / 2, top + 68, bw, 28};
        l.increase = {l.decrease.x + bw + 8, l.decrease.y, bw, 28};
        l.reset = {(w - rw) / 2, top + 104, rw, 26};
    } else if (w >= 152 && h >= 112) {
        const int32_t top = (h - 82) / 2;
        const int32_t bw = (w - 16) / 3;
        const int32_t x = (w - 3 * bw - 8) / 2;
        l.narrow = true;
        l.card = {4, top + 6, w - 8, 36};
        l.decrease = {x, top + 50, bw, 26};
        l.increase = {x + bw + 4, top + 50, bw, 26};
        l.reset = {x + 2 * (bw + 4), top + 50, bw, 26};
    } else {
        return l;
    }
    l.interactive = fits(l.card, size) && fits(l.decrease, size) &&
                    fits(l.increase, size) && fits(l.reset, size);
    return l;
}

void format_value(int32_t value, char (&out)[12]) {
    char reversed[10];
    uint32_t magnitude = value < 0 ? 0u - static_cast<uint32_t>(value)
                                   : static_cast<uint32_t>(value);
    uint32_t count = 0;
    do {
        reversed[count++] = static_cast<char>('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude);
    uint32_t index = 0;
    if (value < 0) out[index++] = '-';
    while (count) out[index++] = reversed[--count];
    out[index] = 0;
}

void centered_text(const ApplicationContext& c, Rect r, const char* text, uint32_t color) {
    if (r.width < 8 || r.height < 8 || !text) return;
    char clipped[32];
    int32_t n = 0;
    const int32_t capacity = minv(31, r.width / 8);
    while (n < capacity && text[n]) {
        clipped[n] = text[n];
        ++n;
    }
    clipped[n] = 0;
    if (n) c.services->draw_text(c, r.x + (r.width - n * 8) / 2,
                                r.y + (r.height - 8) / 2, clipped, color);
}

bool enabled(const CounterState& s, CounterButton b) {
    switch (b) {
        case CounterButton::Decrease: return s.value > MinValue;
        case CounterButton::Increase: return s.value < MaxValue;
        case CounterButton::Reset: return true;
        default: return false;
    }
}

CounterButton hit(const Layout& l, int32_t x, int32_t y) {
    if (!l.interactive) return CounterButton::None;
    if (contains(l.decrease, x, y)) return CounterButton::Decrease;
    if (contains(l.increase, x, y)) return CounterButton::Increase;
    if (contains(l.reset, x, y)) return CounterButton::Reset;
    return CounterButton::None;
}

void clear_press(CounterState& s) {
    s.pressed = CounterButton::None;
    s.pressed_window = InvalidHandle;
}

void clear_input(CounterState& s) {
    clear_press(s);
    s.hovered = CounterButton::None;
}

void rounded_panel(const ApplicationContext& c, Rect r, int32_t radius, uint32_t color) {
    if (r.width < 3 || r.height < 3) return;
    if (c.services->fill_rounded_rect(c, r, radius, Border) != Result::Ok) return;
    c.services->fill_rounded_rect(c, {r.x + 1, r.y + 1, r.width - 2, r.height - 2}, radius - 1, color);
}

void draw_button(const ApplicationContext& c, const CounterState& s, Rect r,
                 CounterButton button, const char* text, bool focused) {
    const bool available = enabled(s, button);
    const bool primary = button == CounterButton::Increase;
    const bool hover = focused && s.hovered == button;
    const bool pressed = hover && s.pressed == button;
    uint32_t bg = Secondary;
    uint32_t fg = Foreground;
    if (!available) {
        fg = Disabled;
    } else if (primary) {
        bg = pressed ? 0x005EC7 : hover ? 0x3395FF : 0x007AFF;
        fg = White;
    } else {
        bg = pressed ? 0xC7DDF8 : hover ? 0xDDEBFC : Secondary;
    }
    rounded_panel(c, r, 5, bg);
    centered_text(c, r, text, fg);
}

Result on_create(Application& app, ApplicationContext&) {
    if (!app.state) return Result::InvalidArgument;
    CounterState& s = *static_cast<CounterState*>(app.state);
    s.value = 0;
    clear_input(s);
    return Result::Ok;
}

Result on_start(Application&, ApplicationContext&) {
    return Result::Ok;
}

void on_draw(Application& app, const ApplicationContext& c, const DrawContext& dc) {
    if (!app.state || !c.services || dc.window != c.window) return;
    const Size size = dc.client_size;
    if (size.width <= 0 || size.height <= 0 || size.width > 8192 || size.height > 8192) return;
    const CounterState& s = *static_cast<const CounterState*>(app.state);
    if (c.services->fill_rect(c, {0, 0, size.width, size.height}, Background) != Result::Ok) return;
    const Layout l = make_layout(size);
    char value[12];
    format_value(s.value, value);
    if (!l.interactive) {
        if (size.height >= 32) {
            centered_text(c, {0, 0, size.width, size.height / 2}, value, Foreground);
            if (size.width >= 72) {
                centered_text(c, {0, size.height / 2, size.width, size.height - size.height / 2}, "Too small", Muted);
            }
        } else {
            centered_text(c, {0, 0, size.width, size.height}, value, Foreground);
        }
        return;
    }
    if (l.heading.height > 0) centered_text(c, l.heading, "COUNTER", Muted);
    rounded_panel(c, l.card, 10, White);
    centered_text(c, {l.card.x + 4, l.card.y, l.card.width - 8, l.card.height}, value, Foreground);
    draw_button(c, s, l.decrease, CounterButton::Decrease, l.narrow ? "-" : "- Decrease", dc.focused);
    draw_button(c, s, l.increase, CounterButton::Increase, l.narrow ? "+" : "+ Increase", dc.focused);
    draw_button(c, s, l.reset, CounterButton::Reset, "Reset", dc.focused);
}

void on_event(Application& app, ApplicationContext& c, const AppEvent& e) {
    if (!app.state || !c.services || e.window != c.window) return;
    CounterState& s = *static_cast<CounterState*>(app.state);
    const CounterState before = s;
    switch (e.type) {
        case AppEventType::PointerCancel:
        case AppEventType::FocusLost:
        case AppEventType::Minimized:
        case AppEventType::CloseRequest:
        case AppEventType::Resize:
        case AppEventType::Maximized:
        case AppEventType::Restored:
            clear_input(s);
            break;
        case AppEventType::MouseMove:
        case AppEventType::MouseDown:
        case AppEventType::MouseUp: {
            WindowInfo info = {};
            if (c.services->query_window(c, &info) != Result::Ok ||
                !info.focused || (info.state != WindowState::Normal && info.state != WindowState::Maximized)) {
                clear_input(s);
                break;
            }
            const Layout l = make_layout(info.client_size);
            const CounterButton target = hit(l, e.x, e.y);
            s.hovered = enabled(s, target) ? target : CounterButton::None;
            if (e.type == AppEventType::MouseDown) {
                clear_press(s);
                if (e.buttons == 1u && enabled(s, target)) {
                    s.pressed = target;
                    s.pressed_window = e.window;
                }
            } else if (e.type == AppEventType::MouseMove) {
                if (e.buttons != 1u) clear_press(s);
            } else {
                const bool click = e.buttons == 0u && s.pressed_window == e.window &&
                                   s.pressed == target && enabled(s, target);
                clear_press(s);
                if (click) {
                    switch (target) {
                        case CounterButton::Increase: ++s.value; break;
                        case CounterButton::Decrease: --s.value; break;
                        case CounterButton::Reset: s.value = 0; break;
                        default: break;
                    }
                }
                if (!enabled(s, target)) s.hovered = CounterButton::None;
            }
            break;
        }
        default:
            return;
    }
    if (before.value != s.value || before.hovered != s.hovered ||
        before.pressed != s.pressed || before.pressed_window != s.pressed_window ||
        e.type == AppEventType::Resize) {
        c.services->invalidate(c);
    }
}

[[maybe_unused]] bool on_close_request(Application& app, ApplicationContext&) {
    if (app.state) clear_input(*static_cast<CounterState*>(app.state));
    return true;
}

[[maybe_unused]] void on_destroy(Application& app, ApplicationContext&) {
    if (!app.state) return;
    CounterState& s = *static_cast<CounterState*>(app.state);
    s.value = 0;
    clear_input(s);
}

static_assert(sizeof(CounterState) <= ModuleABI::MaxStateBytes, "Counter state exceeds SDK capacity");
static_assert(alignof(CounterState) <= ModuleABI::MaxStateAlignment, "Counter state alignment exceeds SDK capacity");

} // namespace

#if !defined(YUANXIANGOS_COUNTER_USER_BUILD)
extern "C" __attribute__((visibility("default"))) int32_t yuanxiangos_module_query(
    const ModuleABI::HostInfo* host, ModuleABI::ModuleInfo* out) {
    if (!out || !ModuleABI::compatible_host(host)) return -1;

    auto& m = out->manifest;
    m.magic = ModuleABI::Magic;
    m.abi_version = ModuleABI::Version;
    m.struct_size = sizeof(ModuleABI::Manifest);
    m.app_id = CounterAppId;
    m.flags = ModuleABI::ShowInDock | ModuleABI::ShowInLauncher |
              ModuleABI::Minimizable | ModuleABI::Maximizable;
    m.icon = static_cast<uint32_t>(IconId::Generic);
    m.kind = static_cast<uint32_t>(AppKind::NormalWindow);
    m.default_width = 400;
    m.default_height = 320;
    m.compact_width = 320;
    m.compact_height = 260;
    m.state_size = sizeof(CounterState);
    m.state_alignment = alignof(CounterState);
    for (uint32_t i = 0; i < ModuleABI::NameCapacity; ++i) m.name[i] = 0;
    for (uint32_t i = 0; i < ModuleABI::TitleCapacity; ++i) m.window_title[i] = 0;
    const char name[] = "Counter";
    for (uint32_t i = 0; i < sizeof(name); ++i) {
        m.name[i] = name[i];
        m.window_title[i] = name[i];
    }

    auto& cb = out->callbacks;
    cb.struct_size = sizeof(ModuleABI::Callbacks);
    cb.on_create = reinterpret_cast<uintptr_t>(&on_create);
    cb.on_start = reinterpret_cast<uintptr_t>(&on_start);
    cb.on_draw = reinterpret_cast<uintptr_t>(&on_draw);
    cb.on_event = reinterpret_cast<uintptr_t>(&on_event);
    cb.on_update = 0;
    cb.on_close_request = reinterpret_cast<uintptr_t>(&on_close_request);
    cb.on_destroy = reinterpret_cast<uintptr_t>(&on_destroy);
    return 0;
}
#endif // YUANXIANGOS_COUNTER_USER_BUILD

} // namespace YuanxiangOS
