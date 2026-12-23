#include <graphos/user_gui.h>
#include <graphos/shell_session.h>
#include <graphos/shell_editor.h>
#include <graphos/ssh.h>

namespace U = GraphOS::UserABI;
namespace G = GraphOS::UserGUI;
namespace S = GraphOS::Shell;

GRAPHOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    6, U::ShowInDock | U::ShowInLauncher | U::Minimizable | U::Maximizable,
    760, 420, 320, 240, "Terminal", "GraphOS Terminal"
};

namespace {
G::Canvas canvas;
S::Editor editor;
S::Session session;
constexpr unsigned Rows = 128;
constexpr unsigned Columns = 60;
char lines[Rows][Columns + 1] = {};
unsigned current = 0, count = 1, column = 0;
const char prompt[] = "graphos> ";
const char* commands[] = {"help", "version", "netstat", "uptime", "clear", "exit", "ls", "cd", "pwd", "cat", "ps", "free", "sshd"};

void newline() {
    current = (current + 1) % Rows;
    if (count < Rows) ++count;
    column = 0;
    lines[current][0] = 0;
}
void append(const char* text) {
    while (*text) {
        char c = *text++;
        if (c == '\r') continue;
        if (c == '\n') { newline(); continue; }
        if (c < 32 || c > 126) c = '?';
        if (column == Columns) newline();
        lines[current][column++] = c;
        lines[current][column] = 0;
    }
}
void clear_screen() {
    current = column = 0;
    count = 1;
    lines[0][0] = 0;
}
bool start(const U::ClientInfo& client) {
    append("Welcome to GraphOS Pacific\nGraphOS Terminal (gsh)\nType help to list available commands.\n");
    const char marker[] = "[TERMINAL] CPL3 START PASS\r\n";
    return client.window && G::log(marker, sizeof(marker) - 1);
}
bool ssh_command(const char* text, unsigned size) {
#if defined(__x86_64__)
    namespace SSH = GraphOS::UserABI::SSH;
    if (size < 4 || !S::equals(text, 4, "sshd") || (size > 4 && text[4] != ' ')) return false;
    SSH::ServiceStatus status = {};
    const int32_t result = SSH::service_status(status);
    if (result != 0) {
        append(result == U::PermissionDenied ? "SSH management permission denied.\n" : "SSH management unavailable.\n");
        return true;
    }
    if (S::equals(text, size, "sshd status")) {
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
void submit() {
    append(prompt);
    append(editor.text());
    append("\n");
    editor.remember();
    if (S::equals(editor.text(), editor.size(), "exit")) U::exit(0);
    if (S::equals(editor.text(), editor.size(), "clear")) clear_screen();
    else if (editor.size() && !ssh_command(editor.text(), editor.size())) {
        session.execute_line(editor.text(), [](void*, const char* text) { append(text); }, nullptr);
        if (S::equals(editor.text(), editor.size(), "help")) {
            append("Local service management: sshd start | stop | status\n");
        }
    }
    editor.clear();
}
bool event(const U::Event& e) {
    if (e.type != static_cast<uint32_t>(U::EventType::KeyDown)) return false;
    switch (e.key) {
        case 10: case 13: submit(); return true;
        case 8: case 127: return editor.backspace();
        case 128: return editor.older();
        case 129: return editor.newer();
        case 130: return editor.left();
        case 131: return editor.right();
        case 9: return editor.complete(commands, sizeof(commands) / sizeof(commands[0]));
        default: return e.key >= 32 && e.key <= 126 && editor.insert(static_cast<char>(e.key));
    }
}
void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0x141820u);
    if (client.width < 40 || client.height < 40) return;
    int available = (client.width - 20) / 9;
    unsigned width = static_cast<unsigned>(available > 60 ? 60 : available);
    int visible = (client.height - 40) / 18;
    if (visible > 56) visible = 56;
    if (visible < 0) visible = 0;
    unsigned shown = count < static_cast<unsigned>(visible) ? count : static_cast<unsigned>(visible);
    unsigned first = (current + Rows + 1 - shown) % Rows;
    int y = 10;
    for (unsigned i = 0; i < shown; ++i) {
        char row[Columns + 1];
        unsigned n = 0;
        const char* source = lines[(first + i) % Rows];
        while (n < width && source[n]) { row[n] = source[n]; ++n; }
        row[n] = 0;
        c.text(10, y, row, 0xDCE3EBu);
        y += 18;
    }
    char input[Columns + 1];
    unsigned n = 0;
    const unsigned prefix = S::length(prompt);
    while (n < prefix && n < width) { input[n] = prompt[n]; ++n; }
    unsigned space = width - n;
    unsigned begin = space && editor.cursor() >= space ? editor.cursor() - space + 1 : 0;
    for (unsigned i = begin; n < width && i < editor.size(); ++i) input[n++] = editor.text()[i];
    input[n] = 0;
    c.text(10, y, input, 0x85E0AEu);
    if (client.focused && space) {
        unsigned cursor = prefix + editor.cursor() - begin;
        if (cursor < width) c.fill_rect(10 + static_cast<int>(cursor) * 9, y + 15, 8, 2, 0x85E0AEu);
    }
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    const G::Callbacks callbacks = {start, event, draw};
    G::run(callbacks, canvas);
}
