#include <yuanxiangos/system_brand.h>
#include <yuanxiangos/user_gui.h>
#include <yuanxiangos/shell_session.h>
#include <yuanxiangos/shell_editor.h>
#include <yuanxiangos/shell_worker_client.h>
#include <yuanxiangos/ssh.h>
#include <yuanxiangos/log_client.h>
#include "service_abi_test.h"
#include "scrollback.h"
#include "foreground_client.h"
#include <yuanxiangos/background_jobs.h>

namespace U = YuanxiangOS::UserABI;
namespace G = YuanxiangOS::UserGUI;
namespace S = YuanxiangOS::Shell;

YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    6, U::ShowInDock | U::ShowInLauncher | U::Minimizable | U::Maximizable,
    760, 420, 320, 240, "Terminal", YUANXIANGOS_PRODUCT_NAME " Terminal",
    U::ApplicationType::Gui, U::GuiMode, U::LaunchPolicy::SingleInstance,
    0, 1, 0, "terminal", {"term"}
};

namespace {
G::Canvas canvas;
S::Editor editor;
S::Session session;
YuanxiangOS::Terminal::ForegroundClient foreground;
YuanxiangOS::Shell::BackgroundJobs background_jobs;
namespace P = YuanxiangOS::UserABI::Process;

#if defined(__x86_64__)
YuanxiangOS::ShellWorker::Client shell_worker;
#endif
constexpr unsigned Rows = 1024;
constexpr unsigned StorageColumns = 60;
constexpr unsigned MaxDisplayColumns = 504;
using namespace YuanxiangOSTerminal;
Scrollback<Rows, StorageColumns> history;
unsigned visibleRows = 1;
Scrollbar currentBar = {};
const char prompt[] = YUANXIANGOS_PRODUCT_SHELL_PROMPT;
const char* commands[] = {"help", "version", "netstat", "uptime", "clear", "exit", "ls", "cd", "pwd", "cat", "ps", "free", "sshd", "service", "server", "logs", "jobs", "cancel-job"};

bool draggingScrollbar = false;
int scrollbarGrab = 0;

void append(const char* text) {
    history.append(text);
}
void clear_screen() {
    history.clear();
    draggingScrollbar = false;
}
bool start(const U::ClientInfo& client) {
    append("Welcome to " YUANXIANGOS_PRODUCT_RELEASE "\n" YUANXIANGOS_PRODUCT_NAME " Terminal (gsh)\nType help to list available commands.\n");
    const char marker[] = "[TERMINAL] CPL3 START PASS\r\n";
    return client.window && G::log(marker, sizeof(marker) - 1);
}
bool ssh_command(const char* text, unsigned size) {
#if defined(__x86_64__)
    namespace SSH = YuanxiangOS::UserABI::SSH;
    if (size < 4 || !S::equals(text, 4, "sshd") || (size > 4 && text[4] != ' ')) return false;
    SSH::ServiceStatus status = {};
    const int32_t result = SSH::service_status(status);
    if (result != 0) {
        if (result == U::PermissionDenied) {
            const char marker[] = "[TERMINAL] SSH MANAGEMENT PERMISSION DENIED\r\n";
            G::log(marker, sizeof(marker) - 1);
        }
        append(result == U::PermissionDenied ? "SSH management permission denied.\n" : "SSH management unavailable.\n");
        return true;
    }
    if (S::equals(text, size, "sshd status")) {
        const char marker[] = "[TERMINAL] SSH MANAGEMENT STATUS AUTHORIZED\r\n";
        G::log(marker, sizeof(marker) - 1);
        append(status.configured ? "Configuration: provisioned\n" : "Configuration: not provisioned\n");
        append(status.enabled ? "Enabled: yes\n" : "Enabled: no\n");
        append(status.network_ready ? "Network: ready\n" : "Network: waiting\n");
        const char* states[] = {"Stopped", "Starting", "Running", "Stopping", "Failed"};
        append("Service: ");
        append(status.state < 5 ? states[status.state] : "Unknown");
        append("\n");
        char number[16] = {};
        uint32_t length = 0;
        S::decimal(number, length, status.port);
        append("Port: ");
        append(number);
        append("\n");
        if (status.state == static_cast<uint32_t>(SSH::ServiceState::Failed)) {
            length = 0;
            S::decimal(number, length, status.exit_code);
            number[length] = 0;
            append("Exit code: ");
            append(number);
            append("\n");
        }
        return true;
    }
    const bool start = S::equals(text, size, "sshd start");
    const bool stop = S::equals(text, size, "sshd stop");
    if (!start && !stop) {
        append("Usage: sshd start | stop | status\n");
        return true;
    }
    if (!status.configured) {
        append("SSH is not provisioned. Configure deployment keys first.\n");
        return true;
    }
    if (SSH::service_enable(start) != 0) {
        append("SSH service request rejected.\n");
        return true;
    }
    const char* marker = start ? "[TERMINAL] SSH START REQUEST ACCEPTED\r\n" : "[TERMINAL] SSH STOP REQUEST ACCEPTED\r\n";
    unsigned marker_bytes = 0;
    while (marker[marker_bytes]) ++marker_bytes;
    G::log(marker, marker_bytes);
    append(start ? "SSH start requested.\n" : "SSH stop requested.\n");
    if (start && !status.network_ready) append("Waiting for network configuration.\n");
    append("Use sshd status to check completion.\n");
    return true;
#else
    (void)text;
    (void)size;
    return false;
#endif
}
void shell_output(void*, const char* text) {
    append(text);
}

#if defined(__x86_64__)
bool worker_output(void*, const char* text) {
    append(text);
    return true;
}
#endif

bool foreground_active() { return foreground.active() || background_jobs.active(); }

void append_job_number(uint32_t value) {
    char text[11]{};
    uint32_t pos = 10;
    do { text[--pos] = static_cast<char>('0' + value % 10); value /= 10; } while (value);
    append(text + pos);
}

bool job_output(uint32_t handle, bool error_stream, const uint8_t* data, uint32_t bytes) {
    append("\n[job "); append_job_number(handle);
    append(error_stream ? " stderr] " : " stdout] ");
    char text[YuanxiangOS::UserABI::Tty::TransferCapacity + 1]{};
    for (uint32_t i = 0; i < bytes; ++i) {
        const uint8_t c = data[i];
        text[i] = c == 10 || c == 13 || c == 9 || (c >= 32 && c <= 126) ? static_cast<char>(c) : '?';
    }
    append(text);
    return true;
}

void job_completed(uint32_t handle, const YuanxiangOS::UserABI::Process::LaunchInfo& info) {
    namespace J = YuanxiangOS::UserABI::Process;
    const char* marker = info.state == J::Completed ? "[BACKGROUND] COMPLETED\r\n" :
        info.state == J::Cancelled ? "[BACKGROUND] CANCELLED\r\n" :
        info.state == J::Faulted ? "[BACKGROUND] FAULTED\r\n" : "[BACKGROUND] FAILED\r\n";
    U::write_log(marker, S::length(marker));
    const char prefix[] = "[BACKGROUND] EXIT STATUS ";
    char evidence[48]{};
    uint32_t pos = 0;
    for (uint32_t i = 0; prefix[i]; ++i) evidence[pos++] = prefix[i];
    char reverse[10]{};
    uint32_t count = 0, value = info.exit_status;
    do { reverse[count++] = static_cast<char>('0' + value % 10); value /= 10; } while (value);
    while (count) evidence[pos++] = reverse[--count];
    evidence[pos++] = '\r'; evidence[pos++] = '\n';
    U::write_log(evidence, pos);
    append("\n[job "); append_job_number(handle);
    append(" finished, state "); append_job_number(info.state);
    append(", status "); append_job_number(info.exit_status);
    append("]\n");
}

bool foreground_idle() {
    const bool foreground_changed = foreground.poll(shell_output, nullptr);
    const bool background_changed = background_jobs.poll(job_output, job_completed);
    return foreground_changed || background_changed;
}

bool builtin_command(const char* name) {
    for (const auto* command : commands)
        if (S::equals(name, S::length(name), command)) return true;
    return false;
}

bool registered_commands(bool list) {
    static P::CommandInfo entries[P::MaxCommands];
    const char* names[sizeof(commands) / sizeof(commands[0]) + P::MaxCommands * 5];
    unsigned count = 0;
    for (const auto* command : commands) names[count++] = command;
    for (uint32_t i = 0; i < P::MaxCommands; ++i) {
        auto& entry = entries[i];
        if (P::command_at(i, entry) != 1) break;
        if (entry.command[0] && !builtin_command(entry.command)) names[count++] = entry.command;
        if (list) {
            append(entry.command);
            for (uint32_t a = 0; a < entry.alias_count && a < 4; ++a) {
                append(" / ");
                append(entry.aliases[a]);
            }
            append("\n");
        }
        for (uint32_t a = 0; a < entry.alias_count && a < 4; ++a)
            if (entry.aliases[a][0] && !builtin_command(entry.aliases[a])) names[count++] = entry.aliases[a];
    }
    return !list && editor.complete(names, count);
}
void submit() {
    history.follow();
    draggingScrollbar = false;
    append(prompt);
    append(editor.text());
    append("\n");
    editor.remember();
    S::Arguments parsed{};
    const auto parse_result = parsed.parse(editor.text());
    if (parse_result == S::ParseResult::UnsupportedOperator) {
        S::Pipeline plan{};
        if (plan.parse(editor.text()) == S::PipelineResult::Ok && plan.background) {
            P::LaunchRequest request{};
            request.version = P::LaunchVersion;
            request.struct_size = sizeof(request);
            for (uint32_t i = 0; i < sizeof(request.command) - 1 && editor.text()[i]; ++i)
                request.command[i] = editor.text()[i];
            for (uint32_t i = 0; i < sizeof(request.cwd) - 1 && session.cwd()[i]; ++i)
                request.cwd[i] = session.cwd()[i];
            const int32_t handle = background_jobs.launch(request);
            if (handle > 0) {
                append("[job "); append_job_number(static_cast<uint32_t>(handle)); append(" submitted]\n");
                const char marker[] = "[BACKGROUND] SUBMITTED\r\n";
                U::write_log(marker, sizeof(marker) - 1);
                const char prefix[] = "[BACKGROUND] HANDLE ";
                char evidence[48]{};
                uint32_t pos = 0;
                for (uint32_t i = 0; prefix[i]; ++i) evidence[pos++] = prefix[i];
                char reverse[10]{};
                uint32_t count = 0, value = static_cast<uint32_t>(handle);
                do { reverse[count++] = static_cast<char>('0' + value % 10); value /= 10; } while (value);
                while (count) evidence[pos++] = reverse[--count];
                evidence[pos++] = '\r'; evidence[pos++] = '\n';
                U::write_log(evidence, pos);
            } else append("Background job request rejected.\n");
            editor.clear();
            return;
        }
        const int32_t result = foreground.launch(editor.text(), session.cwd());
        if (result <= 0) append("Application launch request rejected.\n");
        editor.clear();
        return;
    }
    if (parse_result != S::ParseResult::Ok) {
        if (parse_result != S::ParseResult::Empty) append("Invalid command syntax or unsupported operator.\n");
        editor.clear();
        return;
    }
    if (S::equals(parsed.at(0), S::length(parsed.at(0)), "jobs")) {
        if (parsed.count != 1) append("Usage: jobs\n");
        else if (!background_jobs.active()) append("No active background jobs.\n");
        else background_jobs.visit([](uint32_t handle, const P::LaunchInfo& info) {
            append("[job "); append_job_number(handle);
            append("] ");
            switch (info.state) {
                case 0: case P::Pending: append("pending"); break;
                case P::Running: append("running"); break;
                case P::Completed: append("completed"); break;
                case P::Cancelled: append("cancelled"); break;
                case P::Faulted: append("faulted"); break;
                case P::LaunchFailed: append("launch failed"); break;
                default: append("finishing"); break;
            }
            append("\n");
        });
        editor.clear();
        return;
    }
    if (S::equals(parsed.at(0), S::length(parsed.at(0)), "cancel-job")) {
        uint32_t handle = 0;
        bool valid = parsed.count == 2;
        if (valid) {
            const char* value = parsed.at(1);
            valid = value && value[0];
            for (uint32_t i = 0; valid && value[i]; ++i) {
                if (value[i] < '0' || value[i] > '9') { valid = false; break; }
                const uint32_t digit = static_cast<uint32_t>(value[i] - '0');
                if (handle > (0x7fffffffu - digit) / 10u) { valid = false; break; }
                handle = handle * 10u + digit;
            }
        }
        if (!valid || !handle) append("Usage: cancel-job JOB_ID\n");
        else if (background_jobs.cancel(handle) == 0) {
            append("Job cancellation requested.\n");
            const char marker[] = "[BACKGROUND] CANCEL REQUESTED\r\n";
            U::write_log(marker, sizeof(marker) - 1);
        }
        else append("Background job not found or cancellation rejected.\n");
        editor.clear();
        return;
    }
    if (!builtin_command(parsed.at(0))) {
        const int32_t result = foreground.launch(editor.text(), session.cwd());
        if (result <= 0) append("Application launch request rejected.\n");
        editor.clear();
        return;
    }
    if (S::equals(editor.text(), editor.size(), "exit")) U::exit(0);
#if defined(__x86_64__)
    if (S::equals(editor.text(), editor.size(), "service abi-test")) {
        const bool passed = YuanxiangOS::TerminalTest::service_abi_test();
        const char* marker = passed ? "[SERVICE-ABI] AUTHORIZED ARGUMENT VALIDATION PASS\r\n" : "[SERVICE-ABI] AUTHORIZED ARGUMENT VALIDATION FAILED\r\n";
        unsigned length = 0;
        while (marker[length]) ++length;
        G::log(marker, length);
        append(passed ? "Service ABI diagnostics passed.\n" : "Service ABI diagnostics failed.\n");
        editor.clear();
        return;
    }
#endif
    if (S::equals(editor.text(), editor.size(), "clear")) clear_screen();
    else if (editor.size() && !ssh_command(editor.text(), editor.size())) {
        uint32_t result = 255;
#if defined(__x86_64__)
        if (YuanxiangOS::Management::LogClient::recognizes(editor.text())) {
            const auto log_result = YuanxiangOS::Management::LogClient::execute(editor.text(), shell_output, nullptr);
            const char* marker = log_result == 0 ? "[TERMINAL] LOG QUERY PASS\r\n" : "[TERMINAL] LOG QUERY REJECTED\r\n";
            unsigned marker_bytes = 0;
            while (marker[marker_bytes]) ++marker_bytes;
            G::log(marker, marker_bytes);
            editor.clear();
            return;
        }
        // Keep local management operations in the verified frontend.
        // Ordinary shell commands execute in the unprivileged worker.
        if (YuanxiangOS::Management::ServerClient::recognizes(editor.text()) ||
            S::equals(parsed.at(0), S::length(parsed.at(0)), "cd") ||
            S::equals(parsed.at(0), S::length(parsed.at(0)), "pwd") ||
            S::equals(parsed.at(0), S::length(parsed.at(0)), "ls") ||
            S::equals(parsed.at(0), S::length(parsed.at(0)), "cat")) {
            result = session.execute_line(editor.text(), shell_output, nullptr);
        } else {
            if (!shell_worker.connect() ||
                !shell_worker.execute(editor.text(), worker_output, nullptr, result)) {
                shell_worker.close();
                append("Shell worker unavailable or disconnected.\n");
            } else {
                const char marker[] = "[TERMINAL] PTY WORKER COMMAND PASS\r\n";
                G::log(marker, sizeof(marker) - 1);
            }
        }
#else
        result = session.execute_line(editor.text(), shell_output, nullptr);
#endif
#if defined(__x86_64__)
        if (YuanxiangOS::Management::ServerClient::recognizes(editor.text())) {
            const char* marker = result == 0 ? "[TERMINAL] SERVICE COMMAND PASS\r\n" : "[TERMINAL] SERVICE COMMAND REJECTED\r\n";
            unsigned length = 0;
            while (marker[length]) ++length;
            G::log(marker, length);
        }
#else
        (void)result;
#endif
        if (S::equals(editor.text(), editor.size(), "help")) {
#if defined(__x86_64__)
            append("System logs: logs [source] [debug|info|warn|error]\nExamples: logs, logs http, logs error\n");
#endif
            append("Local server management: server status\nservice list\nservice status NAME | start NAME | stop NAME\nsshd start | stop | status (compatibility)\n");
        append("Background jobs: COMMAND & | jobs | cancel-job JOB_ID\n");
            append("Registered applications:\n");
            registered_commands(true);
        }
    }
    editor.clear();
}
bool event(const U::Event& e) {
    if (e.type == static_cast<uint32_t>(U::EventType::MouseWheel)) {
        const unsigned steps = e.action_id > 127u ? 127u : e.action_id;
        return history.scroll(static_cast<int>(steps * 3u) * (e.key == 1u ? 1 : -1), visibleRows);
    }
    if (e.type == static_cast<uint32_t>(U::EventType::PointerCancel) ||
        e.type == static_cast<uint32_t>(U::EventType::FocusLost) ||
        e.type == static_cast<uint32_t>(U::EventType::Resize) ||
        e.type == static_cast<uint32_t>(U::EventType::Minimized)) {
        draggingScrollbar = false;
        return true;
    }
    if (e.type == static_cast<uint32_t>(U::EventType::MouseUp)) {
        draggingScrollbar = false;
        return false;
    }
    if (e.type == static_cast<uint32_t>(U::EventType::MouseDown) && (e.buttons & 1u)) {
        const auto& bar = currentBar;
        if (bar.maximum && G::contains(e.x, e.y, bar.x - 4, bar.y, bar.width + 8, bar.height)) {
            if (e.y >= bar.thumb_y && e.y < bar.thumb_y + bar.thumb_height) {
                draggingScrollbar = true;
                scrollbarGrab = e.y - bar.thumb_y;
            } else {
                return history.scroll(e.y < bar.thumb_y ? static_cast<int>(visibleRows) : -static_cast<int>(visibleRows), visibleRows);
            }
        }
        return false;
    }
    if (e.type == static_cast<uint32_t>(U::EventType::MouseMove) && draggingScrollbar) {
        if (!(e.buttons & 1u)) { draggingScrollbar = false; return false; }
        const unsigned before = history.offset();
        history.set_offset(currentBar.offset_at(e.y, scrollbarGrab), visibleRows);
        return before != history.offset();
    }
    if (e.type != static_cast<uint32_t>(U::EventType::KeyDown)) return false;
    // Page keys are independent from Up/Down command history.
    if (e.key == 133u || e.key == 135u) return history.scroll(static_cast<int>(visibleRows), visibleRows);
    if (e.key == 134u || e.key == 136u) return history.scroll(-static_cast<int>(visibleRows), visibleRows);
    if (foreground.active()) {
        history.follow();
        draggingScrollbar = false;
        return foreground.key(e.key);
    }
    if (e.key == 3) {
        append(prompt);
        append(editor.text());
        append("^C\n");
        editor.clear();
        return true;
    }
    if (e.key == 4) {
        if (!editor.size()) U::exit(0);
        return false;
    }
    if (e.key == 10 || e.key == 13 || e.key == 8 || e.key == 127 || e.key == 9 ||
        (e.key >= 128u && e.key <= 131u) || (e.key >= 32u && e.key <= 126u)) {
        if (history.offset()) {
            history.follow();
            draggingScrollbar = false;
            U::request_redraw(e.window);
        }
    }
    switch (e.key) {
        case 10: case 13: submit(); return true;
        case 8: case 127: return editor.backspace();
        case 128: return editor.older();
        case 129: return editor.newer();
        case 130: return editor.left();
        case 131: return editor.right();
        case 9: return registered_commands(false);
        default: return e.key >= 32 && e.key <= 126 && editor.insert(static_cast<char>(e.key));
    }
}
// Multiple adjacent text commands form one visual row without changing
// the wire ABI or introducing artificial line breaks.
void draw_text_row(G::Canvas& c, int y, const char* text, uint32_t color) {
    unsigned pos = 0;
    while (text[pos]) {
        char segment[U::DrawTextCapacity]{};
        unsigned n = 0;
        while (n < sizeof(segment) - 1 && text[pos + n]) {
            segment[n] = text[pos + n];
            ++n;
        }
        c.text(Padding + static_cast<int>(pos) * CellWidth, y, segment, color);
        pos += n;
    }
}

void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0x141820u);
    if (client.width < 120 || client.height < 58) {
        currentBar = {};
        visibleRows = 1;
        draggingScrollbar = false;
        return;
    }
    const unsigned available = static_cast<unsigned>((client.width - 36) / CellWidth);
    const unsigned width = available < MaxDisplayColumns ? available : MaxDisplayColumns;
    const unsigned segmentCapacity = U::DrawTextCapacity - 1;
    constexpr unsigned InputCapacity = S::Editor::Capacity + sizeof(prompt) - 1;
    const unsigned inputWidth = width < InputCapacity ? width : InputCapacity;
    const unsigned reserved = 4 + (inputWidth + segmentCapacity - 1) / segmentCapacity;
    const unsigned commandBudget = U::DrawCommandCapacity - reserved;
    int visible = (client.height - 40) / RowHeight;
    if (visible > static_cast<int>(MaxVisibleRows)) visible = MaxVisibleRows;
    if (visible < 1) visible = 1;
    visibleRows = static_cast<unsigned>(visible);
    history.set_width(width, visibleRows);
    // Count actual text segments, not worst-case full-width rows. This
    // preserves vertical screen utilization for ordinary short output.
    const unsigned total = history.wrapped_count(width);
    const unsigned bottom = total - history.offset();
    unsigned used = 0, fitted = 0;
    char measure[MaxDisplayColumns + 1];
    while (fitted < visibleRows && fitted < bottom) {
        history.wrapped_row(bottom - fitted - 1, width, measure);
        unsigned length = 0;
        while (measure[length]) ++length;
        const unsigned cost = (length + segmentCapacity - 1) / segmentCapacity;
        if (used + cost > commandBudget) break;
        used += cost;
        ++fitted;
    }
    if (fitted < visibleRows && fitted < bottom) {
        visibleRows = fitted ? fitted : 1;
        history.clamp(visibleRows);
    }
    const unsigned first = history.first(visibleRows);
    int y = Padding;
    // Wrap retained rows instead of discarding their right-hand text.
    const unsigned wrapWidth = width ? width : 1;
    const unsigned totalWrapped = history.wrapped_count(wrapWidth);
    const unsigned end = totalWrapped - history.offset();
    for (unsigned i = first; i < end; ++i) {
        char row[MaxDisplayColumns + 1];
        history.wrapped_row(i, wrapWidth, row);
        draw_text_row(c, y, row, 0xDCE3EBu);
        y += RowHeight;
    }
    currentBar = scrollbar(client.width, client.height, totalWrapped, visibleRows, history.offset());
    if (currentBar.maximum) {
        const auto& bar = currentBar;
        c.fill_rect(bar.x, bar.y, bar.width, bar.height, 0x252B35u);
        c.rounded_rect(bar.x, bar.thumb_y, bar.width, bar.thumb_height, 4, 0x748294u);
    }
    if (history.offset()) {
        c.text(Padding, client.height - 22, "History - type to return", 0xAAB6C5u);
        return;
    }
    if (foreground.active()) {
        c.text(Padding, client.height - 22, "Running - Ctrl+C cancel / Ctrl+D EOF", 0xAAB6C5u);
        return;
    }
    char input[MaxDisplayColumns + 1];
    unsigned n = 0;
    const unsigned prefix = S::length(prompt);
    while (n < prefix && n < width) { input[n] = prompt[n]; ++n; }
    const unsigned space = width - n;
    const unsigned begin = space && editor.cursor() >= space ? editor.cursor() - space + 1 : 0;
    for (unsigned i = begin; n < width && i < editor.size(); ++i) input[n++] = editor.text()[i];
    input[n] = 0;
    draw_text_row(c, y, input, 0x85E0AEu);
    if (client.focused && space) {
        const unsigned cursor = prefix + editor.cursor() - begin;
        if (cursor < width) c.fill_rect(Padding + static_cast<int>(cursor) * CellWidth, y + 15, CellWidth, 2, 0x85E0AEu);
    }
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    const G::Callbacks callbacks = {start, event, draw, foreground_idle, 2, foreground_active};
    G::run(callbacks, canvas);
}
