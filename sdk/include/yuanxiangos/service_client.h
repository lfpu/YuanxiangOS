#ifndef YUANXIANGOS_SERVICE_CLIENT_H
#define YUANXIANGOS_SERVICE_CLIENT_H

#include "service.h"
#include "shell.h"

#if defined(__x86_64__)
namespace YuanxiangOS::Management {
namespace S = UserABI::Service;

// Shared command frontend. The transport determines authority; parsing a
// command never grants permissions. Kernel syscalls enforce authorization.
class ServiceClient {
public:
    using Output = void (*)(void*, const char*);
    struct Operations {
        int32_t (*enumerate)(uint32_t, S::Entry&);
        int32_t (*inspect)(uint32_t, S::Status&);
        int32_t (*enable)(uint32_t, bool);
    };

    explicit ServiceClient(Operations operations) : operations_(operations) {}

    static Operations user_transport() {
        return {S::enumerate, S::inspect, S::enable};
    }

    static bool recognizes(const char* command) {
        if (!command) return false;
        while (*command == ' ') ++command;
        const char prefix[] = "service";
        for (unsigned i = 0; prefix[i]; ++i)
            if (*command++ != prefix[i]) return false;
        return !*command || *command == ' ';
    }

    uint32_t execute(const char* line, Output output, void* context) const {
        if (!output) return 1;
        if (!operations_.enumerate || !operations_.inspect || !operations_.enable)
            return fail(output, context, "Service management unavailable.\n");
        if (!recognizes(line)) return usage(output, context);
        while (*line == ' ') ++line;
        line += 7;
        char action[16] = {};
        char name[S::NameCapacity] = {};
        if (!token(line, action, sizeof(action)) || !token(line, name, sizeof(name)))
            return usage(output, context);
        while (*line == ' ') ++line;
        if (*line) return usage(output, context);
        if (equal(action, "list") && !name[0]) return list(output, context);
        const bool status = equal(action, "status");
        const bool start = equal(action, "start");
        const bool stop = equal(action, "stop");
        if ((!status && !start && !stop) || !name[0]) return usage(output, context);
        S::Entry entry = {};
        bool found = false;
        for (uint32_t i = 0; i < S::Capacity; ++i) {
            const int32_t result = operations_.enumerate(i, entry);
            if (result < 0) return error(result, output, context);
            if (!result) break;
            if (result != 1 || !valid_entry(entry)) return invalid_response(output, context);
            if (equal(entry.name, name)) { found = true; break; }
        }
        if (!found) return fail(output, context, "Service not found.\n");
        if (status) {
            S::Status info = {};
            const int32_t result = operations_.inspect(entry.id, info);
            if (result != 0) return error(result, output, context);
            if (!valid_status(info, entry.id)) return invalid_response(output, context);
            output(context, "Service: "); output(context, entry.name); output(context, "\n");
            const char* states[] = {"Stopped", "Starting", "Running", "Stopping", "Failed"};
            output(context, "State: "); output(context, states[info.state]); output(context, "\n");
            output(context, info.configured ? "Configured: yes\n" : "Configured: no\n");
            output(context, info.enabled ? "Enabled: yes\n" : "Enabled: no\n");
            number(output, context, "PID: ", info.pid);
            number(output, context, "Exit code: ", info.exit_code);
            return 0;
        }
        const int32_t result = operations_.enable(entry.id, start);
        if (result != 0) return error(result, output, context);
        output(context, start ? "Service start requested.\n" : "Service stop requested.\n");
        output(context, "Use service status NAME to check completion.\n");
        return 0;
    }

private:
    Operations operations_;

    static bool equal(const char* a, const char* b) {
        while (*a && *a == *b) { ++a; ++b; }
        return *a == *b;
    }

    static bool token(const char*& input, char* output, unsigned capacity) {
        while (*input == ' ') ++input;
        unsigned count = 0;
        while (*input && *input != ' ') {
            if (count + 1 >= capacity) return false;
            output[count++] = *input++;
        }
        output[count] = 0;
        return true;
    }

    static bool valid_entry(const S::Entry& entry) {
        if (entry.version != S::InterfaceVersion || !entry.id || !entry.name[0]) return false;
        for (unsigned i = 0; i < sizeof(entry.name); ++i) {
            const char c = entry.name[i];
            if (!c) return true;
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
        }
        return false;
    }

    static bool valid_status(const S::Status& status, uint32_t id) {
        return status.version == S::InterfaceVersion && status.id == id &&
               status.state <= static_cast<uint32_t>(S::State::Failed) &&
               status.configured <= 1u && status.enabled <= 1u && !status.reserved;
    }

    uint32_t list(Output output, void* context) const {
        output(context, "ID SERVICE\n");
        for (uint32_t i = 0; i < S::Capacity; ++i) {
            S::Entry entry = {};
            const int32_t result = operations_.enumerate(i, entry);
            if (result < 0) return error(result, output, context);
            if (!result) return 0;
            if (result != 1 || !valid_entry(entry)) return invalid_response(output, context);
            char row[64] = {};
            uint32_t offset = 0;
            Shell::decimal(row, offset, entry.id);
            Shell::append(row, offset, " ");
            Shell::append(row, offset, entry.name);
            Shell::append(row, offset, "\n");
            row[offset] = 0;
            output(context, row);
        }
        return 0;
    }

    static void number(Output output, void* context, const char* label, uint32_t value) {
        char row[64] = {};
        uint32_t offset = 0;
        Shell::append(row, offset, label);
        Shell::decimal(row, offset, value);
        Shell::append(row, offset, "\n");
        row[offset] = 0;
        output(context, row);
    }

    static uint32_t fail(Output output, void* context, const char* text) {
        output(context, text);
        return 1;
    }

    static uint32_t usage(Output output, void* context) {
        return fail(output, context, "Usage: service list | status NAME | start NAME | stop NAME\n");
    }

    static uint32_t invalid_response(Output output, void* context) {
        return fail(output, context, "Invalid service management response.\n");
    }

    static uint32_t error(int32_t result, Output output, void* context) {
        if (result == UserABI::PermissionDenied)
            return fail(output, context, "Service management permission denied.\n");
        if (result == UserABI::NotImplemented)
            return fail(output, context, "Service management unavailable.\n");
        if (result == UserABI::WouldBlock)
            return fail(output, context, "Service manager not ready.\n");
        if (result == S::NotFound)
            return fail(output, context, "Service not found.\n");
        return fail(output, context, "Service management request rejected.\n");
    }
};

}
#endif
#endif
