#ifndef YUANXIANGOS_SHELL_SESSION_H
#define YUANXIANGOS_SHELL_SESSION_H
#include "shell.h"
#include "shell_path.h"
#include "system_query.h"
#include "server_client.h"
#include "log_client.h"

namespace YuanxiangOS::Shell {
class Session {
public:
    using Output = void (*)(void*, const char*);
    const char* cwd() const { return cwd_; }
    uint32_t execute_line(const char* line, Output output, void* context) {
#if defined(__x86_64__)
        if (Management::LogClient::recognizes(line)) {
            return Management::LogClient::execute(line, output, context);
        }
        if (Management::ServerClient::recognizes(line)) {
            const Management::ServerClient client(Management::ServerClient::user_transport());
            return client.execute(line, output, context);
        }
#endif
        char command[129] = {};
        char argument[129] = {};
        unsigned n = 0, a = 0;
        while (*line == ' ') ++line;
        while (*line && *line != ' ') {
            if (n == 128) return error(output, context, "Command too long.\n");
            command[n++] = *line++;
        }
        while (*line == ' ') ++line;
        while (*line) {
            if (a == 128) return error(output, context, "Argument too long.\n");
            argument[a++] = *line++;
        }
        while (a && argument[a - 1] == ' ') argument[--a] = 0;
        if (!n) return 0;
        if (equals(command, n, "help") && !a) {
            output(context, "Available commands:\nhelp version netstat uptime clear exit\nls cd pwd cat ps free\n");
            return 0;
        }
        if (equals(command, n, "pwd") && !a) {
            output(context, cwd_);
            output(context, "\n");
            return 0;
        }
#if defined(__x86_64__)
        namespace Q = UserABI::SystemQuery;
        if (equals(command, n, "free") && !a) {
            Q::MemoryInfo info = {};
            if (Q::memory(info) != 0) return error(output, context, "Memory information unavailable.\n");
            number(output, context, "Total KiB: ", info.total_pages * (info.page_bytes / 1024u));
            number(output, context, "Free KiB: ", info.free_pages * (info.page_bytes / 1024u));
            number(output, context, "Allocated KiB: ", info.allocated_pages * (info.page_bytes / 1024u));
            number(output, context, "Reserved KiB: ", info.reserved_pages * (info.page_bytes / 1024u));
            return 0;
        }
        if (equals(command, n, "ps") && !a) {
            Q::ProcessList list = {};
            if (Q::processes(list) != 0 || list.count > Q::ProcessCapacity) return error(output, context, "Process information unavailable.\n");
            output(context, "PID   STATE   CPU TICKS\n");
            for (unsigned i = 0; i < list.count; ++i) {
                char row[64] = {};
                uint32_t offset = 0;
                decimal(row, offset, list.entries[i].pid);
                append(row, offset, "     ");
                decimal(row, offset, list.entries[i].state);
                append(row, offset, "       ");
                decimal(row, offset, list.entries[i].cpu_ticks);
                append(row, offset, "\n");
                row[offset] = 0;
                output(context, row);
            }
            return 0;
        }
        const bool cd = equals(command, n, "cd");
        const bool ls = equals(command, n, "ls");
        const bool cat = equals(command, n, "cat");
        if (cd || ls || cat) {
            if (cat && !a) return error(output, context, "Usage: cat FILE\n");
            char path[PathCapacity] = {};
            if (!normalize_path(cwd_, cd && !a ? "/" : argument, path)) return error(output, context, "Invalid path.\n");
            Q::FileEntry info = {};
            if (Q::stat(path, info) != 0) return error(output, context, "Path not found or unavailable.\n");
            if (cd) {
                if (!info.directory) return error(output, context, "Not a directory.\n");
                unsigned i = 0;
                do { cwd_[i] = path[i]; } while (path[i++]);
                return 0;
            }
            if (ls) {
                if (!info.directory) {
                    output(context, info.name);
                    output(context, "\n");
                    return 0;
                }
                for (unsigned i = 0; i < 128; ++i) {
                    const int32_t result = Q::list(path, i, info);
                    if (!result) return 0;
                    if (result < 0) return error(output, context, "Directory read failed.\n");
                    output(context, info.name);
                    output(context, info.directory ? "/\n" : "\n");
                }
                output(context, "[Directory listing limit reached]\n");
                return 0;
            }
            if (info.directory) return error(output, context, "Is a directory.\n");
            constexpr unsigned Limit = 4096;
            unsigned offset = 0;
            while (offset < Limit) {
                char data[Q::ReadCapacity + 1] = {};
                const int32_t bytes = Q::read(path, offset, data, Q::ReadCapacity);
                if (bytes < 0 || bytes > static_cast<int32_t>(Q::ReadCapacity)) return error(output, context, "File read failed.\n");
                if (!bytes) { output(context, "\n"); return 0; }
                for (int32_t i = 0; i < bytes; ++i) {
                    const auto c = static_cast<unsigned char>(data[i]);
                    if (c != 10 && c != 13 && c != 9 && (c < 32 || c > 126)) data[i] = '?';
                }
                data[bytes] = 0;
                output(context, data);
                offset += static_cast<unsigned>(bytes);
            }
            output(context, info.size > Limit ? "\n[Output limited to 4096 bytes]\n" : "\n");
            return 0;
        }
#endif
        char buffer[128] = {};
        const auto result = a ? message("Unsupported command arguments. Use help.\n", 127) : Shell::execute(command, n, buffer, true);
        output(context, result.text);
        return result.status;
    }
private:
    char cwd_[PathCapacity] = "/";
    static uint32_t error(Output output, void* context, const char* text) {
        output(context, text);
        return 1;
    }
    static void number(Output output, void* context, const char* label, uint32_t value) {
        char buffer[64] = {};
        uint32_t offset = 0;
        append(buffer, offset, label);
        decimal(buffer, offset, value);
        append(buffer, offset, "\n");
        buffer[offset] = 0;
        output(context, buffer);
    }
};
}
#endif
