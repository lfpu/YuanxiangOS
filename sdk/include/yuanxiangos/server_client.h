#ifndef YUANXIANGOS_SERVER_CLIENT_H
#define YUANXIANGOS_SERVER_CLIENT_H

#include "server_snapshot.h"
#include "service_client.h"

#if defined(__x86_64__)
namespace YuanxiangOS::Management {

// Shared management frontend. All permissions remain transport-owned.
// A successful control request is not confirmation of service completion.
class ServerClient {
public:
    using Output = ServiceClient::Output;
    struct Operations {
        SnapshotOperations snapshot;
        ServiceClient::Operations service;
    };

    explicit ServerClient(Operations operations) : operations_(operations) {}

    static Operations user_transport() {
        return {user_snapshot_transport(), ServiceClient::user_transport()};
    }

    static bool recognizes(const char* command) {
        if (!command) return false;
        if (ServiceClient::recognizes(command)) return true;
        while (*command == ' ') ++command;
        const char prefix[] = "server";
        for (unsigned i = 0; prefix[i]; ++i, ++command)
            if (*command != prefix[i]) return false;
        return !*command || *command == ' ';
    }

    uint32_t execute(const char* command, Output output, void* context) const {
        if (!output) return 1;
        if (ServiceClient::recognizes(command))
            return ServiceClient(operations_.service).execute(command, output, context);
        if (!recognizes(command)) return usage(output, context);
        while (*command == ' ') ++command;
        command += 6;
        while (*command == ' ') ++command;
        const char action[] = "status";
        for (unsigned i = 0; action[i]; ++i, ++command)
            if (*command != action[i]) return usage(output, context);
        while (*command == ' ') ++command;
        if (*command) return usage(output, context);
        ServerSnapshot snapshot{};
        const int32_t result = collect_snapshot(operations_.snapshot, snapshot);
        if (result != 0) {
            if (result == UserABI::PermissionDenied)
                output(context, "Service management permission denied.\n");
            else if (result == UserABI::WouldBlock)
                output(context, "Service manager not ready.\n");
            else if (result == UserABI::NotImplemented)
                output(context, "Server status unavailable.\n");
            else output(context, "Server status query rejected.\n");
            return 1;
        }
        output(context, "Server status (sequential observations)\n");
        number(output, context, "Total pages: ", snapshot.memory.total_pages);
        number(output, context, "Free pages: ", snapshot.memory.free_pages);
        number(output, context, "Reserved pages: ", snapshot.memory.reserved_pages);
        number(output, context, "Allocated pages: ", snapshot.memory.allocated_pages);
        number(output, context, "Page bytes: ", snapshot.memory.page_bytes);
        number(output, context, "Processes: ", snapshot.processes.count);
        output(context, "PID STATE TICKS\n");
        for (uint32_t i = 0; i < snapshot.processes.count; ++i) {
            const auto& entry = snapshot.processes.entries[i];
            char row[64]{};
            uint32_t offset = 0;
            Shell::decimal(row, offset, entry.pid);
            Shell::append(row, offset, " ");
            Shell::decimal(row, offset, entry.state);
            Shell::append(row, offset, " ");
            Shell::decimal(row, offset, entry.cpu_ticks);
            Shell::append(row, offset, "\n");
            row[offset] = 0;
            output(context, row);
        }
        if (snapshot.network_result == 0) {
            output(context, snapshot.network.link_up ? "Network: up\n" : "Network: down\n");
            address(output, context, "Address: ", snapshot.network.address);
            address(output, context, "Netmask: ", snapshot.network.netmask);
            address(output, context, "Gateway: ", snapshot.network.gateway);
        } else if (snapshot.network_result == UserABI::PermissionDenied) {
            output(context, "Network status: permission denied\n");
        } else {
            output(context, "Network status: unavailable\n");
        }
        number(output, context, "Services: ", snapshot.service_count);
        const char* states[] = {"Stopped", "Starting", "Running", "Stopping", "Failed"};
        for (uint32_t i = 0; i < snapshot.service_count; ++i) {
            const auto& row = snapshot.services[i];
            output(context, row.entry.name);
            output(context, ": ");
            output(context, states[row.status.state]);
            output(context, row.status.configured ? " configured" : " unconfigured");
            output(context, row.status.enabled ? " enabled" : " disabled");
            output(context, "\n");
            number(output, context, "  PID: ", row.status.pid);
            number(output, context, "  Exit code: ", row.status.exit_code);
        }
        return 0;
    }

private:
    Operations operations_;

    static uint32_t usage(Output output, void* context) {
        output(context, "Usage: server status\n");
        return 1;
    }

    static void number(Output output, void* context, const char* label, uint32_t value) {
        char row[64]{};
        uint32_t offset = 0;
        Shell::append(row, offset, label);
        Shell::decimal(row, offset, value);
        Shell::append(row, offset, "\n");
        row[offset] = 0;
        output(context, row);
    }

    static void address(Output output, void* context, const char* label, uint32_t value) {
        char row[64]{};
        uint32_t offset = 0;
        Shell::append(row, offset, label);
        Shell::ipv4(row, offset, value);
        Shell::append(row, offset, "\n");
        row[offset] = 0;
        output(context, row);
    }
};

}
#endif
#endif
