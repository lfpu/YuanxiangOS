#ifndef YUANXIANGOS_SHELL_COMMAND_RESOLVER_H
#define YUANXIANGOS_SHELL_COMMAND_RESOLVER_H

#include "application_execution_policy.h"
#include "../../sdk/include/yuanxiangos/shell_path.h"
#include "../../sdk/include/yuanxiangos/shell_arguments.h"

namespace YuanxiangOS::Loader {

class ShellCommandResolver {
public:
    static Result resolve(const ApplicationRegistry& registry, const Shell::Arguments& args,
                          const char* cwd, AppId& id, uint32_t& mode) {
        id = 0;
        mode = 0;
        if (!args.count || args.count > Shell::ArgumentCapacity || !cwd || cwd[0] != '/')
            return Result::InvalidArgument;
        const char* command = args.at(0);
        if (!command || !command[0]) return Result::InvalidArgument;
        bool explicit_path = false;
        uint32_t length = 0;
        while (length < Shell::CommandLineCapacity && command[length]) {
            if (command[length] == '/') explicit_path = true;
            ++length;
        }
        const ApplicationRegistry::Entry* entry = nullptr;
        if (explicit_path) {
            char path[Shell::PathCapacity]{};
            if (!Shell::normalize_path(cwd, command, path)) return Result::InvalidArgument;
            const auto* file = FS::find(path);
            if (file) entry = registry.find_executable(file);
        } else {
            entry = registry.find_command(command);
            // Default executable search path is /Applications. Manifest
            // command names and aliases take precedence over filenames.
            if (!entry) {
                char path[Shell::PathCapacity] = "/Applications/";
                uint32_t cursor = sizeof("/Applications/") - 1;
                if (cursor + length >= sizeof(path)) return Result::InvalidArgument;
                for (uint32_t i = 0; i < length; ++i) path[cursor++] = command[i];
                const bool suffix = length >= 4 && command[length-4] == '.' &&
                    command[length-3] == 'x' && command[length-2] == 'a' &&
                    command[length-1] == 'p';
                if (!suffix) {
                    if (cursor + sizeof(".xap") > sizeof(path)) return Result::InvalidArgument;
                    for (char ch : ".xap") path[cursor++] = ch;
                } else path[cursor] = 0;
                const auto* file = FS::find(path);
            if (file) entry = registry.find_executable(file);
            }
        }
        if (!entry) return Result::NotFound;
        const auto& manifest = entry->manifest;
        uint32_t selected = 0;
        if (manifest.application_type == UserABI::ApplicationType::Cli) selected = UserABI::CliMode;
        else if (manifest.application_type == UserABI::ApplicationType::Gui) selected = UserABI::GuiMode;
        else if (manifest.application_type == UserABI::ApplicationType::DualMode) selected = UserABI::CliMode;
        else return Result::PermissionDenied;
        const auto result = ApplicationExecutionPolicy::ordinary(registry, manifest.app_id, selected, args.count - 1);
        if (result != Result::Ok) return result;
        if (selected == UserABI::GuiMode && args.count != 1) return Result::InvalidArgument;
        id = manifest.app_id;
        mode = selected;
        return Result::Ok;
    }
};

}
#endif
