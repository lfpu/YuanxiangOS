#ifndef YUANXIANGOS_WINDOW_MANAGER_H
#define YUANXIANGOS_WINDOW_MANAGER_H

#include "../apps/app_services.h"
#include "../apps/app_event.h"

namespace YuanxiangOS {

struct WindowSpec {
    const char* title;
    Size size;
    AppKind kind;
    bool minimizable;
    bool maximizable;
    bool resizable;
};

class WindowManager {
public:
    static constexpr uint32_t Capacity = 16;
    static void init(Rect work_area, int32_t title_height);
    static Result create(AppInstanceHandle owner, const WindowSpec& spec, WindowHandle* out);
    static Result destroy(WindowHandle window, AppInstanceHandle owner);
    static Result query(WindowHandle window, WindowInfo* out);
    static Result show(WindowHandle window);
    static Result focus(WindowHandle window);
    static Result minimize(WindowHandle window);
    static Result restore(WindowHandle window);
    static Result toggle_maximize(WindowHandle window);
    static Result move(WindowHandle window, int32_t x, int32_t y);
    static Result request_close(WindowHandle window);
    static WindowHandle focused();
    static WindowHandle modal();
    static WindowHandle hit_test(int32_t x, int32_t y);
    static WindowHandle at_z(uint32_t index);
    static uint32_t count();
    static const char* title(WindowHandle window);
    static Result set_title(WindowHandle window, AppInstanceHandle owner, const char* title);
    static bool visible(WindowHandle window);
    static Result dispatch(WindowHandle window, AppEvent event);
    static void invalidate(WindowHandle window);
    static bool take_dirty();
    // Consume geometry-only damage independently of content invalidation.
    static bool take_move_damage(Rect& damage);
    static bool take_content_damage(Rect& damage);
};

} // namespace YuanxiangOS

#endif
