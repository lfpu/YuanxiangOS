#ifndef YUANXIANGOS_SSH_TERMINAL_INPUT_H
#define YUANXIANGOS_SSH_TERMINAL_INPUT_H
#include <yuanxiangos/shell_editor.h>

namespace YuanxiangOS::SSH {
enum class TerminalAction { None, Redraw, Submit, Exit, Cancel, Clear };

// Bounded terminal input adapter for an explicitly negotiated PTY session.
// Escape sequences are interpreted locally and never passed to commands.
class TerminalInput {
public:
    Shell::Editor editor;
    TerminalAction feed(uint8_t byte) {
        if (escape_ == 1) {
            escape_ = byte == '[' ? 2 : 0;
            return TerminalAction::None;
        }
        if (escape_ == 2) {
            escape_ = 0;
            bool changed = false;
            switch (byte) {
                case 'A': changed = editor.older(); break;
                case 'B': changed = editor.newer(); break;
                case 'C': changed = editor.right(); break;
                case 'D': changed = editor.left(); break;
                case 'H': editor.home(); changed = true; break;
                case 'F': editor.end(); changed = true; break;
                default:
                    if (byte >= 32 && byte < 64) escape_ = 3;
                    break;
            }
            return changed ? TerminalAction::Redraw : TerminalAction::None;
        }
        if (escape_ == 3) {
            if (byte >= 64 || byte < 32) escape_ = 0;
            return TerminalAction::None;
        }
        if (byte == '\n' && previous_cr_) {
            previous_cr_ = false;
            return TerminalAction::None;
        }
        previous_cr_ = byte == '\r';
        switch (byte) {
            case 27: escape_ = 1; return TerminalAction::None;
            case '\r': case '\n': return TerminalAction::Submit;
            case 3: editor.clear(); return TerminalAction::Cancel;
            case 4: return editor.size() ? TerminalAction::None : TerminalAction::Exit;
            case 12: return TerminalAction::Clear;
            case 1: editor.home(); return TerminalAction::Redraw;
            case 5: editor.end(); return TerminalAction::Redraw;
            case 8: case 127:
                return editor.backspace() ? TerminalAction::Redraw : TerminalAction::None;
            case 9: {
                const char* commands[] = {"help", "version", "netstat", "uptime", "clear", "exit", "ls", "cd", "pwd", "cat", "ps", "free"};
                return editor.complete(commands, sizeof(commands) / sizeof(commands[0])) ? TerminalAction::Redraw : TerminalAction::None;
            }
            default:
                return byte >= 32 && byte <= 126 && editor.insert(static_cast<char>(byte)) ? TerminalAction::Redraw : TerminalAction::None;
        }
    }
private:
    uint8_t escape_ = 0;
    bool previous_cr_ = false;
};
}
#endif
