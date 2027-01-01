#include "serial_management.h"
#include "serial_management_policy.h"
#include "serial_line.h"
#include "service_manager.h"
#include "service_audit.h"
#include "../boot/boot_info.h"
#include "../port.h"
#include "../../sdk/include/yuanxiangos/server_client.h"
#include "../memory/physical_memory.h"
#include "../process/process.h"
#if defined(YUANXIANGOS_USE_LWIP)
#include "../net/lwip_port/adapter.h"
#include "../net/link.h"
#endif

namespace YuanxiangOS::Services::SerialManagement {
namespace {
namespace S = UserABI::Service;
namespace A = Audit;
using Management::ServerClient;
namespace Q = UserABI::SystemQuery;
namespace N = UserABI::Network;

constexpr uint16_t Com1 = 0x3f8;
constexpr unsigned ReceiveBudget = 32;
constexpr unsigned OutputCapacity = 8192;
constexpr unsigned TransmitBudget = 128;

bool initialized = false;
bool active = false;
SerialLine input;
char output_buffer[OutputCapacity]{};
unsigned output_head = 0;
unsigned output_count = 0;
bool output_overflow = false;

void output(void*, const char* text) {
    while (*text) {
        if (output_count == OutputCapacity) {
            output_overflow = true;
            return;
        }
        const unsigned tail = (output_head + output_count) % OutputCapacity;
        output_buffer[tail] = *text++;
        ++output_count;
    }
}

void transmit() {
    for (unsigned i = 0; i < TransmitBudget && output_count; ++i) {
        const uint8_t status = inb(Com1 + 5);
        if (status == 0xffu || !(status & 0x20u)) break;
        outb(Com1, static_cast<uint8_t>(output_buffer[output_head]));
        output_head = (output_head + 1u) % OutputCapacity;
        --output_count;
    }
    if (!output_count && output_overflow) {
        output_overflow = false;
        output(nullptr, "\r\n[SERIAL-MGMT] OUTPUT TRUNCATED\r\n");
    }
}

int32_t enumerate(uint32_t index, S::Entry& entry) {
    entry = {};
    int32_t result = UserABI::PermissionDenied;
    if (active) {
        ServiceId id = 0;
        const char* name = nullptr;
        if (!Manager::ready()) result = UserABI::WouldBlock;
        else if (index >= Manager::count()) result = 0;
        else if (Manager::enumerate(index, id, name)) {
            entry.version = S::InterfaceVersion;
            entry.id = id;
            for (unsigned i = 0; i + 1 < sizeof(entry.name) && name[i]; ++i)
                entry.name[i] = name[i];
            result = 1;
        } else result = UserABI::InvalidArgument;
    }
    A::record(A::Origin::LocalSerial, A::Operation::Enumerate, 0, index, result);
    return result;
}

int32_t inspect(uint32_t id, S::Status& status) {
    status = {};
    int32_t result = UserABI::PermissionDenied;
    if (active) {
        ServiceStatus info{};
        if (!Manager::ready()) result = UserABI::WouldBlock;
        else if (!Manager::inspect(id, info)) result = S::NotFound;
        else {
            status = {S::InterfaceVersion, id, static_cast<uint32_t>(info.state),
                      info.configured ? 1u : 0u, info.enabled ? 1u : 0u,
                      info.pid, info.exit_code, 0};
            result = 0;
        }
    }
    A::record(A::Origin::LocalSerial, A::Operation::Inspect, 0, id, result);
    return result;
}

int32_t control(uint32_t id, bool requested) {
    int32_t result = UserABI::PermissionDenied;
    if (active) {
        if (!Manager::ready()) result = UserABI::WouldBlock;
        else result = Manager::request_enabled(id, requested) ? 0 : UserABI::InvalidArgument;
    }
    A::record(A::Origin::LocalSerial, requested ? A::Operation::Enable : A::Operation::Disable,
              0, id, result);
    return result;
}

bool equal(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

void number(uint64_t value) {
    char digits[21]{};
    unsigned count = 0;
    do {
        digits[count++] = static_cast<char>('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (count) {
        const char text[] = {digits[--count], 0};
        output(nullptr, text);
    }
}

void audit() {
    output(nullptr, "Audit count: "); number(A::count());
    output(nullptr, " overwritten: "); number(A::overwritten());
    output(nullptr, "\r\nSEQ MS ORIGIN OP PID TARGET RESULT\r\n");
    for (uint32_t i = 0; i < A::count(); ++i) {
        A::Record record{};
        if (!A::read(i, record)) break;
        number(record.sequence); output(nullptr, " ");
        number(record.monotonic_ms); output(nullptr, " ");
        number(static_cast<uint32_t>(record.origin)); output(nullptr, " ");
        number(static_cast<uint32_t>(record.operation)); output(nullptr, " ");
        number(record.pid); output(nullptr, " ");
        number(record.target); output(nullptr, " ");
        if (record.result < 0) {
            output(nullptr, "-");
            number(static_cast<uint64_t>(-static_cast<int64_t>(record.result)));
        } else number(static_cast<uint32_t>(record.result));
        output(nullptr, "\r\n");
    }
    output(nullptr, "[SERIAL-MGMT] AUDIT END\r\n");
}

int32_t snapshot_memory(Q::MemoryInfo& result) {
    result = {};
    if (!active) return UserABI::PermissionDenied;
    if (!Memory::PhysicalMemory::ready()) return UserABI::WouldBlock;
    const auto stats = Memory::PhysicalMemory::stats();
    result = {stats.total_pages, stats.free_pages, stats.reserved_pages,
              stats.allocated_pages, Memory::PageSize};
    return 0;
}

int32_t snapshot_processes(Q::ProcessList& result) {
    result = {};
    if (!active) return UserABI::PermissionDenied;
    if (!Process::Manager::ready()) return UserABI::WouldBlock;
    static_assert(Process::MaxProcesses <= Q::ProcessCapacity, "Process snapshot capacity");
    Process::ProcessInfo entries[Process::MaxProcesses]{};
    result.count = Process::Manager::snapshot_processes(entries, Process::MaxProcesses);
    for (uint32_t i = 0; i < result.count; ++i)
        result.entries[i] = {entries[i].pid, static_cast<uint32_t>(entries[i].state), entries[i].cpu_ticks};
    return 0;
}

int32_t snapshot_network(N::Status& result) {
    result = {};
    if (!active) return UserABI::PermissionDenied;
#if defined(YUANXIANGOS_USE_LWIP)
    if (!Net::Lwip::ready())
        return Net::Link::ready() ? N::NetworkUnavailable : N::NoNetworkAdapter;
    result = {Net::Lwip::address(), Net::Lwip::netmask(), Net::Lwip::gateway(),
              Net::Lwip::connected() ? 1u : 0u};
    return 0;
#else
    return UserABI::NotImplemented;
#endif
}

void execute(const char* line) {
    if (!active) return;
    if (equal(line, "help")) {
        output(nullptr, "server status\r\nservice list | status NAME | start NAME | stop NAME\r\naudit | help\r\n");
    } else if (equal(line, "audit")) {
        audit();
    } else if (ServerClient::recognizes(line)) {
        const ServerClient client({{enumerate, inspect, snapshot_memory, snapshot_processes, snapshot_network},
                                   {enumerate, inspect, control}});
        const uint32_t result = client.execute(line, output, nullptr);
        output(nullptr, result == 0 ? "[SERIAL-MGMT] COMMAND PASS\r\n" : "[SERIAL-MGMT] COMMAND REJECTED\r\n");
    } else {
        output(nullptr, "Unknown management command. Use help.\r\n");
    }
    output(nullptr, "yuanxiangos-admin> ");
}
}

void initialize() {
    if (initialized) return;
    initialized = true;
    const auto* boot = Boot::info();
    const char* command_line = boot && (boot->flags & (1u << 2)) && boot->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
    const auto mode = SerialPolicy::parse(command_line);
    // Restrict operator control to explicit Headless deployments. A serial
    // transport is an administrator trust boundary, not an authentication API.
    active = mode == SerialPolicy::Mode::Local && Boot::mode() == Boot::Mode::Headless;
    if (active) {
        output(nullptr, "\r\n[SERIAL-MGMT] LOCAL ADMIN ENABLED\r\nyuanxiangos-admin> ");
    } else {
        output(nullptr, mode == SerialPolicy::Mode::Invalid
            ? "[SERIAL-MGMT] POLICY REJECTED\r\n" : "[SERIAL-MGMT] DISABLED\r\n");
    }
}

bool enabled() { return active; }

void poll() {
    transmit();
    if (!active) return;
    // Preserve runtime scheduling even if the serial peer is continuously busy.
    // Do not accept another command until the prior response drains.
    if (output_count) return;
    for (unsigned i = 0; i < ReceiveBudget; ++i) {
        const uint8_t status = inb(Com1 + 5);
        if (status == 0xffu) return;
        if (status & 0x1eu) input.invalidate();
        if (!(status & 1u)) return;
        const uint8_t byte = inb(Com1);
        if (status & 0x1eu) continue;
        const auto result = input.feed(byte);
        if (result == SerialLine::Result::Ready) {
            execute(input.text());
            break;
        }
        if (result == SerialLine::Result::Rejected) {
            output(nullptr, "[SERIAL-MGMT] INPUT REJECTED\r\nyuanxiangos-admin> ");
            break;
        }
    }
}

}
