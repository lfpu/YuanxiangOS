#ifndef YUANXIANGOS_USER_APPLICATION_H
#define YUANXIANGOS_USER_APPLICATION_H

#include "../apps/application.h"
#include "../fs.h"

namespace YuanxiangOS {
namespace Process {

// Trusted bridge between ApplicationManager and isolated user processes.
// The descriptor contains supervisor-owned adapter callbacks only.
class UserApplication {
public:
    static Result register_app(const FS::Entry& executable, AppId* registered_id = nullptr);
    // Resolve only an already registered immutable executable entry.
    // No filename-based lookup, manifest execution or new registration.
    static AppId registered_id_for(const FS::Entry* executable);
    static void flush_pending();
};

}
}

#endif
