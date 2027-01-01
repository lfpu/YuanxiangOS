#ifndef YUANXIANGOS_FILE_DISPLAY_POLICY_H
#define YUANXIANGOS_FILE_DISPLAY_POLICY_H

#include "file_open_policy.h"

namespace YuanxiangOS::FileDisplayPolicy {

// Presentation metadata only. Never use these categories to authorize execution.
enum class Kind : uint8_t {
    File, Folder, Application, Service, System, Diagnostic, TextDocument, Package
};

using Lookup = const FS::Entry* (*)(const char*);

inline bool text_extension(const char* name) {
    if (!name) return false;
    uint32_t length = 0;
    while (length < 256 && name[length]) ++length;
    if (length < 4 || length == 256) return false;
    const char* suffix = name + length - 4;
    using FileOpenPolicy::lower;
    return suffix[0] == '.' && lower(suffix[1]) == 't' &&
           lower(suffix[2]) == 'x' && lower(suffix[3]) == 't';
}

inline Kind classify(const FS::Entry* entry, FileOpenPolicy::Decision decision, Lookup lookup) {
    using Action = FileOpenPolicy::Action;
    if (!entry || !entry->name || decision.action == Action::Invalid) return Kind::File;
    if (decision.action == Action::Directory) return Kind::Folder;
    if (decision.action == Action::Launch) return Kind::Application;
    if (decision.action == Action::NotLaunchable) {
        if (lookup) {
            if (entry == lookup("/Applications/SSHService.xap") ||
                entry == lookup("/Applications/HTTPService.xap") ||
                entry == lookup("/Applications/WebManagement.xap")) return Kind::Service;
            if (entry == lookup("/Applications/ShellWorker.xap")) return Kind::System;
            if (entry == lookup("/Applications/Counter.xap") ||
                entry == lookup("/Applications/UserProbe.xap")) return Kind::Diagnostic;
        }
        return Kind::Package;
    }
    return text_extension(entry->name) ? Kind::TextDocument : Kind::File;
}

constexpr const char* label(Kind kind) {
    switch (kind) {
    case Kind::Folder: return "Folder";
    case Kind::Application: return "Application";
    case Kind::Service: return "Service";
    case Kind::System: return "System";
    case Kind::Diagnostic: return "Diagnostic";
    case Kind::TextDocument: return "Text Document";
    case Kind::Package: return "Package";
    default: return "File";
    }
}

}
#endif
