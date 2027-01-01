#ifndef YUANXIANGOS_PROCESS_STARTUP_CONTEXT_H
#define YUANXIANGOS_PROCESS_STARTUP_CONTEXT_H

#include "../../sdk/include/yuanxiangos/startup.h"
#include "../../sdk/include/yuanxiangos/user_manifest.h"

namespace YuanxiangOS::Process {

// Trusted kernel input only. Future user-originated requests must first copy
// and validate their entire input into kernel-owned storage.
struct StartupRequest {
    uint32_t app_id;
    uint32_t mode;
    uint32_t argc;
    const char* const* argv;
    uint32_t envc;
    const char* const* envp;
    const char* cwd;
    uint64_t context_handle;
    uint32_t stdin_handle;
    uint32_t stdout_handle;
    uint32_t stderr_handle;
};

class StartupImage {
public:
    alignas(16) uint8_t data[UserABI::StartupMaxBytes]{};
    uint32_t used = 0;

    bool build(const StartupRequest& request, uint64_t user_base) {
        using namespace UserABI;
        used = 0;
        for (auto& byte : data) byte = 0;
        if (!user_base || (user_base & 15u) || user_base > UINT64_MAX - StartupMaxBytes ||
            !request.app_id || (request.mode != GuiMode && request.mode != CliMode &&
            request.mode != ServiceMode && request.mode != InternalMode && request.mode != DiagnosticMode) ||
            !request.argc || request.argc > StartupMaxArguments || !request.argv ||
            request.envc > StartupMaxEnvironment || (request.envc && !request.envp) ||
            !request.cwd || request.cwd[0] != '/') return false;
        StartupContext context{};
        context.magic = StartupMagic;
        context.version = StartupVersion;
        context.struct_size = sizeof(context);
        context.app_id = request.app_id;
        context.execution_mode = request.mode;
        context.argc = request.argc;
        context.envc = request.envc;
        context.context_handle = request.context_handle;
        context.stdin_handle = request.stdin_handle;
        context.stdout_handle = request.stdout_handle;
        context.stderr_handle = request.stderr_handle;
        uint32_t cursor = sizeof(context);
        const uint32_t argv_offset = cursor;
        cursor += (request.argc + 1u) * sizeof(uint64_t);
        const uint32_t envp_offset = cursor;
        cursor += (request.envc + 1u) * sizeof(uint64_t);
        context.argv = user_base + argv_offset;
        context.envp = user_base + envp_offset;
        for (uint32_t i = 0; i < request.argc; ++i) {
            uint64_t address = 0;
            if (!append_string(request.argv[i], StartupStringCapacity, user_base, cursor, address)) return false;
            if (!i && !request.argv[i][0]) return false;
            write_bytes(argv_offset + i * sizeof(address), &address, sizeof(address));
        }
        for (uint32_t i = 0; i < request.envc; ++i) {
            uint64_t address = 0;
            const char* value = request.envp[i];
            if (!append_string(value, StartupStringCapacity, user_base, cursor, address)) return false;
            uint32_t separator = 0;
            while (value[separator] && value[separator] != '=') ++separator;
            if (!separator || value[separator] != '=') return false;
            write_bytes(envp_offset + i * sizeof(address), &address, sizeof(address));
        }
        if (!append_string(request.cwd, StartupPathCapacity, user_base, cursor, context.cwd)) return false;
        context.total_bytes = cursor;
        write_bytes(0, &context, sizeof(context));
        used = cursor;
        return true;
    }

private:
    void write_bytes(uint32_t offset, const void* source, uint32_t bytes) {
        const auto* input = static_cast<const uint8_t*>(source);
        for (uint32_t i = 0; i < bytes; ++i) data[offset + i] = input[i];
    }

    bool append_string(const char* value, uint32_t limit, uint64_t base,
                       uint32_t& cursor, uint64_t& address) {
        if (!value) return false;
        uint32_t length = 0;
        while (length < limit && value[length]) ++length;
        if (length == limit || cursor > sizeof(data) || length + 1u > sizeof(data) - cursor) return false;
        address = base + cursor;
        write_bytes(cursor, value, length + 1u);
        cursor += length + 1u;
        return true;
    }
};

}
#endif
