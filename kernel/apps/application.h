#ifndef YUANXIANGOS_APPLICATION_H
#define YUANXIANGOS_APPLICATION_H

#include <stdint.h>

namespace YuanxiangOS {

using AppId = uint32_t;
using AppInstanceHandle = uint32_t;
using WindowHandle = uint32_t;
using FileHandle = uint32_t;

constexpr AppId TerminalAppId = 1;
constexpr AppId FilesAppId = 2;
constexpr AppId AboutAppId = 3;
constexpr uint32_t InvalidHandle = 0;

enum class Result : int32_t {
    Ok = 0, InvalidArgument = -1, InvalidHandle = -2,
    Duplicate = -3, CapacityExceeded = -4, NotFound = -5,
    PermissionDenied = -6, Unsupported = -7, Failed = -8,
    Busy = -9, ReadOnly = -10
};

struct Rect { int32_t x, y, width, height; };
struct Size { int32_t width, height; };

enum class AppInstanceState : uint8_t { Free, Creating, Running, Closing };
enum class WindowState : uint8_t { Hidden, Normal, Minimized, Maximized };
enum class AppKind : uint8_t { NormalWindow, ModalDialog };
enum class IconId : uint8_t { Terminal, Files, About, Generic, LogViewer };

struct AppServices;
struct AppEvent;
struct DrawContext;

struct ApplicationContext {
    AppId app_id;
    AppInstanceHandle instance;
    WindowHandle window;
    const AppServices* services;
};

struct Application {
    void* state;
};

struct ApplicationDescriptor {
    AppId id;
    const char* name;
    const char* window_title;
    IconId icon;
    AppKind kind;
    Size default_size;
    Size compact_size;
    uint32_t state_size;
    uint32_t state_alignment;
    bool show_in_dock;
    bool show_in_launcher;
    bool resizable;
    bool minimizable;
    bool maximizable;
    Result (*on_create)(Application&, ApplicationContext&);
    Result (*on_start)(Application&, ApplicationContext&);
    void (*on_draw)(Application&, const ApplicationContext&, const DrawContext&);
    void (*on_event)(Application&, ApplicationContext&, const AppEvent&);
    void (*on_update)(Application&, ApplicationContext&);
    bool (*on_close_request)(Application&, ApplicationContext&);
    void (*on_destroy)(Application&, ApplicationContext&);
};

} // namespace YuanxiangOS

#endif
