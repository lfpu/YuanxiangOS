#ifndef YUANXIANGOS_APPLICATION_MANAGER_H
#define YUANXIANGOS_APPLICATION_MANAGER_H

#include "application.h"
#include "app_event.h"

namespace YuanxiangOS {

// Adapter implemented by the window/system service integration layer.
// All hooks execute synchronously in the GUI thread, never in an IRQ.
struct ApplicationHost {
    const AppServices* services;
    Result (*create_window)(const ApplicationContext&, const ApplicationDescriptor&, WindowHandle*);
    Result (*show_window)(WindowHandle);
    Result (*activate_window)(WindowHandle);
    Result (*minimize_window)(WindowHandle);
    Result (*restore_window)(WindowHandle);
    bool (*is_visible)(WindowHandle);
    void (*cancel_input)(WindowHandle);
    void (*release_resources)(AppInstanceHandle);
    void (*destroy_window)(WindowHandle, AppInstanceHandle);
    void (*invalidate_window)(WindowHandle);
};

class ApplicationManager {
public:
    static constexpr uint32_t RegistryCapacity = 16;
    static constexpr uint32_t InstanceCapacity = 16;
    static constexpr uint32_t StateCapacity = 4096;
    static constexpr uint32_t StateAlignment = 16;
    static constexpr uint32_t PendingCapacity = 64;

    // Idempotent initialization. Bind the host before launching applications.
    static void init();
    static Result bind_host(const ApplicationHost& host);
    static Result register_app(const ApplicationDescriptor& descriptor);
    // Registry removal is permitted only at a quiescent application boundary.
    static Result unregister_app(AppId id);
    static uint32_t registered_count();
    static const ApplicationDescriptor* descriptor_at(uint32_t index);
    static const ApplicationDescriptor* find_descriptor(AppId id);
    static AppInstanceHandle find_instance(AppId id);
    static Result query_context(AppInstanceHandle instance, ApplicationContext* out);
    static Result launch(AppId id, AppInstanceHandle* out_instance);
    static Result request_close(AppInstanceHandle instance);
    static Result minimize(AppInstanceHandle instance);
    static Result restore(AppInstanceHandle instance);
    static Result activate(AppInstanceHandle instance);
    static Result dispatch(AppInstanceHandle instance, const AppEvent& event);
    static void draw(WindowHandle window, const DrawContext& context);
    static void update();
    static void flush_pending();
};

} // namespace YuanxiangOS

#endif
