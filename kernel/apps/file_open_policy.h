#ifndef GRAPHOS_FILE_OPEN_POLICY_H
#define GRAPHOS_FILE_OPEN_POLICY_H

#include "../fs.h"
#include "application.h"

namespace GraphOS::FileOpenPolicy {

enum class Action : uint8_t { Invalid, Directory, Preview, Launch, NotLaunchable };
struct Decision { Action action; AppId app_id; };

constexpr char lower(char value) {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value + ('a' - 'A')) : value;
}

inline bool application_extension(const char* name) {
    if (!name) return false;
    uint32_t length = 0;
    while (length < 256 && name[length]) ++length;
    if (length < 5 || length == 256) return false;
    const char* suffix = name + length - 5;
    return suffix[0] == '.' && lower(suffix[1]) == 'g' &&
           lower(suffix[2]) == 'a' && lower(suffix[3]) == 'p' && lower(suffix[4]) == 'p';
}

inline Decision decide(const FS::Entry* entry, AppId (*registered_id)(const FS::Entry*)) {
    if (!entry || !entry->name) return {Action::Invalid, 0};
    if (entry->is_directory) return {Action::Directory, 0};
    if (application_extension(entry->name)) {
        // An extension alone is never authority to execute a file.
        const AppId id = entry->data && registered_id ? registered_id(entry) : 0;
        return id ? Decision{Action::Launch, id} : Decision{Action::NotLaunchable, 0};
    }
    if (!entry->data && entry->size) return {Action::Invalid, 0};
    return {Action::Preview, 0};
}

}
#endif
