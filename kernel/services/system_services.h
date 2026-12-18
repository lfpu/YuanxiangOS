#ifndef GRAPHOS_SYSTEM_SERVICES_H
#define GRAPHOS_SYSTEM_SERVICES_H

#include "../apps/application_manager.h"
#include "../apps/app_services.h"

namespace GraphOS {

class SystemServices {
public:
    static Result bind_host(void (*cancel_input)(WindowHandle));
    static const AppServices& interface();
    static Result begin_draw(WindowHandle window, Rect client);
    static void end_draw();
    static void release_resources(AppInstanceHandle owner);
};

} // namespace GraphOS

#endif
