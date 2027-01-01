#ifndef YUANXIANGOS_APP_SERVICES_H
#define YUANXIANGOS_APP_SERVICES_H

#include "application.h"

namespace YuanxiangOS {

struct WindowInfo {
    WindowHandle handle;
    AppInstanceHandle owner;
    Rect frame;
    Size client_size;
    WindowState state;
    bool focused;
};

struct DrawContext {
    WindowHandle window;
    Size client_size;
    bool focused;
    bool compact;
};

struct FileInfo {
    char name[32];
    uint32_t size;
    bool is_directory;
};

struct SystemInfo {
    uint32_t screen_width;
    uint32_t screen_height;
    uint32_t bits_per_pixel;
    bool true_color;
};

// Implementations belong to the system service integration layer.
// Validate context ownership and drawing scope before accessing resources.
struct AppServices {
    Result (*query_window)(const ApplicationContext&, WindowInfo*);
    Result (*request_close)(const ApplicationContext&);
    Result (*invalidate)(const ApplicationContext&);
    Result (*get_system_info)(SystemInfo*);
    Result (*fill_rect)(const ApplicationContext&, Rect, uint32_t);
    Result (*draw_rect)(const ApplicationContext&, Rect, uint32_t);
    Result (*draw_text)(const ApplicationContext&, int32_t, int32_t, const char*, uint32_t);
    Result (*fill_rounded_rect)(const ApplicationContext&, Rect, int32_t, uint32_t);
    Result (*draw_line)(const ApplicationContext&, int32_t, int32_t, int32_t, int32_t, uint32_t);
    Result (*list_files)(const ApplicationContext&, const char*, FileInfo*, uint32_t, uint32_t*, bool*);
    Result (*stat_file)(const ApplicationContext&, const char*, FileInfo*);
    Result (*open_file)(const ApplicationContext&, const char*, FileHandle*);
    Result (*read_file)(const ApplicationContext&, FileHandle, void*, uint32_t, uint32_t*);
    Result (*close_file)(const ApplicationContext&, FileHandle);
};

} // namespace YuanxiangOS

#endif
