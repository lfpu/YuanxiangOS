#ifndef GRAPHOS_USER_APPLICATION_H
#define GRAPHOS_USER_APPLICATION_H

#include "../apps/application.h"
#include "../fs.h"

namespace GraphOS {
namespace Process {

// Trusted bridge between ApplicationManager and isolated user processes.
// The descriptor contains supervisor-owned adapter callbacks only.
class UserApplication {
public:
    static Result register_app(const FS::Entry& executable, AppId* registered_id = nullptr);
    static void flush_pending();
};

}
}

#endif
