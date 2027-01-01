#ifndef YUANXIANGOS_PACIFIC_BUILTIN_H
#define YUANXIANGOS_PACIFIC_BUILTIN_H

#include "application_manager.h"

namespace YuanxiangOS {

// Transitional adapter for the existing Pacific application views.
// The desktop owns window chrome and routing; application-specific callbacks
// can be replaced independently by the subsequent application migration.
struct PacificBuiltinCallbacks {
    Result (*create)(Application&, ApplicationContext&);
    Result (*start)(Application&, ApplicationContext&);
    void (*draw)(Application&, const ApplicationContext&, const DrawContext&);
    void (*event)(Application&, ApplicationContext&, const AppEvent&);
    void (*destroy)(Application&, ApplicationContext&);
};

Result register_pacific_builtins(const PacificBuiltinCallbacks& files,
                                 const PacificBuiltinCallbacks& about);

} // namespace YuanxiangOS

#endif
