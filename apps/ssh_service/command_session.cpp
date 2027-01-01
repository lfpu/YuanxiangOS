#include <yuanxiangos/system_brand.h>
#include <yuanxiangos/shell_pipeline.h>
#include "shell_input.h"
#include "command_session.h"
#include <yuanxiangos/shell.h>
#include <yuanxiangos/shell_arguments.h>
#include "terminal_input.h"
#include "terminal_output.h"
#include <yuanxiangos/shell_session.h>
#include <yuanxiangos/shell_worker_client.h>
#include <yuanxiangos/shell_worker_async.h>

namespace YuanxiangOS::SSH {
namespace N = YuanxiangOS::UserABI::Network;
namespace {
constexpr uint32_t LocalChannel = 0;
constexpr uint32_t LocalWindow = 32768;
constexpr uint32_t LocalMaxPacket = 32768;

bool send_control(SocketStream& stream, Transport& transport, uint8_t type, uint32_t remote, uint32_t deadline) {
    uint8_t buffer[8];
    Writer writer(buffer, sizeof(buffer));
    return writer.byte(type) && writer.uint32(remote) && stream.send_packet(transport, writer.result(), deadline);
}

View text_view(const char* text) {
    uint32_t length = 0;
    while (text[length]) ++length;
    return {reinterpret_cast<const uint8_t*>(text), length};
}

// Keep compound parsing outside the large SSH session stack frame.
__attribute__((noinline)) bool is_background_command(const char* command) {
    YuanxiangOS::Shell::Pipeline plan{};
    return plan.parse(command) == YuanxiangOS::Shell::PipelineResult::Ok && plan.background;
}

__attribute__((noinline)) bool is_builtin(const char* command) {
    YuanxiangOS::Shell::Arguments args{};
    const auto parsed = args.parse(command);
    if (parsed == YuanxiangOS::Shell::ParseResult::Ok && args.count) {
        const char* name = args.at(0);
        if (YuanxiangOS::Shell::equals(name, YuanxiangOS::Shell::length(name), "jobs") ||
            YuanxiangOS::Shell::equals(name, YuanxiangOS::Shell::length(name), "cancel-job") ||
            YuanxiangOS::Shell::equals(name, YuanxiangOS::Shell::length(name), "collect-jobs")) return true;
    }
    if (parsed == YuanxiangOS::Shell::ParseResult::UnsupportedOperator) {
        if (is_background_command(command)) return true;
    }
    if (parsed == YuanxiangOS::Shell::ParseResult::UnsupportedOperator) return false;
    if (parsed != YuanxiangOS::Shell::ParseResult::Ok) return true;
    const char* name = args.at(0);
    const char* names[] = {"help", "version", "netstat", "uptime", "ls", "cd", "pwd", "cat", "ps", "free", "service", "server", "sshd", "logs", "clear", "exit"};
    for (const auto* value : names)
        if (YuanxiangOS::Shell::equals(name, YuanxiangOS::Shell::length(name), value)) return true;
    return false;
}

}

bool command_session(SocketStream& stream, Transport& transport, uint32_t deadline) {
    if (!transport.established()) return false;
    View message = {};
    uint32_t remote = 0, window = 0, max_packet = 0;
    bool opened = false;
    bool shell_active = false;
    uint32_t shell_status = 0;
    uint32_t receive_credit = LocalWindow;
    ShellInput shell_input;
    TerminalInput terminal_input;
    TerminalPendingOutput pending_output;
    ShellWorker::Client terminal_worker;
    ShellWorker::AsyncCommand foreground;
    using ForegroundResult = ShellWorker::AsyncCommand::Result;
    bool command_eof = false;
    bool exec_active = false;
    bool channel_eof = false;
    uint32_t command_deadline = 0;
    bool observed_zero_window = false;
    bool pty_active = false;
    uint32_t terminal_columns = 80;
    uint32_t terminal_rows = 24;
    uint8_t buffer[512];
    constexpr uint32_t InteractiveIdleTicks = 30000u;
    constexpr uint32_t InteractivePacketLimit = 65536u;
    for (unsigned attempt = 0; attempt < (pty_active && shell_active ? InteractivePacketLimit : 1024u);) {
        // Idle foreground polling must not consume the SSH packet budget.
        // The independent command deadline bounds execution duration.
        if (pty_active && shell_active) deadline = UserABI::ticks() + InteractiveIdleTicks;
        if (foreground.active()) {
            if (static_cast<int32_t>(command_deadline - UserABI::ticks()) <= 0) return false;
            // Authentication and initial channel deadlines must not expire
            // an otherwise valid running command. Bound each transport
            // operation by both its I/O budget and the command deadline.
            const uint32_t now = UserABI::ticks();
            const uint32_t remaining = command_deadline - now;
            deadline = now + (remaining < 1000u ? remaining : 1000u);
            TerminalOutput output(stream, transport, remote, window, max_packet, deadline, pending_output);
            if (!output.flush()) return false;
            if (!window && !pending_output.empty() && !observed_zero_window) {
                observed_zero_window = true;
                const char marker[] = "[SSH-FLOW] ZERO WINDOW WITH PENDING OUTPUT\r\n";
                UserABI::write_log(marker, sizeof(marker) - 1);
            } else if (window && observed_zero_window) {
                observed_zero_window = false;
                const char marker[] = "[SSH-FLOW] WINDOW RECOVERY\r\n";
                UserABI::write_log(marker, sizeof(marker) - 1);
            }
            if (pending_output.available() >= ShellWorker::MaxOutputBytes * 2u) {
                const auto result = foreground.poll();
                if (result == ForegroundResult::Failed) return false;
                if (result == ForegroundResult::Output || result == ForegroundResult::ErrorOutput) {
                    if (!output.write_bytes(foreground.data(), foreground.bytes(), !pty_active && result == ForegroundResult::ErrorOutput)) return false;
                } else if (result == ForegroundResult::Complete) {
                    shell_status = foreground.status();
                    command_eof = false;
                    if (exec_active || channel_eof) {
                        shell_active = true;
                        terminal_worker.close();
                        const uint32_t drain_deadline = UserABI::ticks() + 1000u;
                        TerminalOutput drain_output(stream, transport, remote, window, max_packet, drain_deadline, pending_output);
                        while (!pending_output.empty()) {
                            if (static_cast<int32_t>(drain_deadline - UserABI::ticks()) <= 0) return false;
                            if (!drain_output.flush()) return false;
                            if (pending_output.empty()) break;
                            View adjustment{};
                            if (!stream.receive_packet(transport, adjustment, drain_deadline)) return false;
                            Reader credit(adjustment);
                            uint8_t code = 0;
                            uint32_t channel = 0, increase = 0;
                            if (!credit.byte(code) || !credit.uint32(channel) || channel != LocalChannel) return false;
                            if (code == 97) return credit.done() && send_control(stream, transport, 97, remote, drain_deadline);
                            if (code == 96 && credit.done()) continue;
                            if (code != 93 || !credit.uint32(increase) || !credit.done() || increase > UINT32_MAX - window) return false;
                            window += increase;
                        }
                        deadline = drain_deadline;
                        Writer status_packet(buffer, sizeof(buffer));
                        if (!status_packet.byte(98) || !status_packet.uint32(remote) || !status_packet.text("exit-status") || !status_packet.boolean(false) || !status_packet.uint32(shell_status) || !stream.send_packet(transport, status_packet.result(), deadline)) return false;
                        return send_control(stream, transport, 96, remote, deadline) && send_control(stream, transport, 97, remote, deadline);
                    }
                    if (pty_active && !output.write(YUANXIANGOS_PRODUCT_SHELL_PROMPT)) return false;
                    continue;
                }
            }
            const auto received = stream.poll_packet(transport, message);
            if (received == SocketStream::ReceiveResult::Failed) return false;
            if (received == SocketStream::ReceiveResult::Pending) {
                if (UserABI::sleep_ticks(1) != 0) return false;
                continue;
            }
        } else if (!stream.receive_packet(transport, message, deadline)) return false;
        ++attempt;
        Reader reader(message);
        uint8_t type = 0;
        if (!reader.byte(type)) return false;
        if (type == 80) {
            View request = {}; bool reply = false;
            if (!reader.string(request, 128) || !reader.boolean(reply)) return false;
            const uint8_t rejected[] = {82};
            if (reply && !stream.send_packet(transport, {rejected, 1}, deadline)) return false;
            continue;
        }
        if (type == 90) {
            View kind = {}; uint32_t sender = 0, credit = 0, maximum = 0;
            if (!reader.string(kind, 64) || !reader.uint32(sender) || !reader.uint32(credit) || !reader.uint32(maximum)) return false;
            Writer writer(buffer, sizeof(buffer));
            if (opened || !equal_text(kind, "session")) {
                if (!writer.byte(92) || !writer.uint32(sender) || !writer.uint32(1) || !writer.text("Channel prohibited") || !writer.text("") || !stream.send_packet(transport, writer.result(), deadline)) return false;
                continue;
            }
            if (!reader.done() || !maximum) return false;
            remote = sender; window = credit; max_packet = maximum; opened = true;
            if (!writer.byte(91) || !writer.uint32(remote) || !writer.uint32(LocalChannel) || !writer.uint32(LocalWindow) || !writer.uint32(LocalMaxPacket) || !stream.send_packet(transport, writer.result(), deadline)) return false;
            continue;
        }
        if (!opened) return false;
        uint32_t recipient = 0;
        if (!reader.uint32(recipient) || recipient != LocalChannel) return false;
        if (type == 93) {
            uint32_t increase = 0;
            if (!reader.uint32(increase) || !reader.done() || increase > UINT32_MAX - window) return false;
            window += increase;
            if (pty_active && !pending_output.empty()) {
                TerminalOutput output(stream, transport, remote, window, max_packet, deadline, pending_output);
                if (!output.flush()) return false;
            }
            continue;
        }
        if (type == 97) return reader.done() && send_control(stream, transport, 97, remote, deadline);
        if (foreground.active() && (type == 94 || type == 96)) {
            if (type == 96) {
                if (!reader.done()) return false;
                if (!command_eof && !foreground.eof()) return false;
                command_eof = true;
                channel_eof = true;
                continue;
            }
            View input{};
            if (!reader.string(input, LocalMaxPacket) || !reader.done() || input.size > receive_credit) return false;
            receive_credit -= input.size;
            for (uint32_t i = 0; i < input.size; ++i) {
                uint8_t byte = input.data[i];
                if (pty_active && byte == 3) {
                    if (!foreground.cancel()) return false;
                    command_eof = true;
                    break;
                }
                if (pty_active && byte == 4) {
                    if (!command_eof && !foreground.eof()) return false;
                    command_eof = true;
                    continue;
                }
                if (command_eof) continue;
                if (pty_active && byte == 13) byte = 10;
                if (!foreground.input(&byte, 1)) return false;
            }
            if (input.size) {
                Writer adjust(buffer, sizeof(buffer));
                if (!adjust.byte(93) || !adjust.uint32(remote) || !adjust.uint32(input.size) || !stream.send_packet(transport, adjust.result(), deadline)) return false;
                receive_credit += input.size;
            }
            continue;
        }
        if (shell_active && (type == 94 || type == 96)) {
            bool finish = type == 96;
            if (finish && !reader.done()) return false;
            if (type == 94) {
                View input = {};
                if (!reader.string(input, LocalMaxPacket) || !reader.done() || input.size > receive_credit) return false;
                receive_credit -= input.size;
                for (uint32_t i = 0; i < input.size; ++i) {
                    if (foreground.active()) {
                        uint8_t byte = input.data[i];
                        if (pty_active && byte == 3) {
                            if (!foreground.cancel()) return false;
                            command_eof = true;
                        } else if (pty_active && byte == 4) {
                            if (!command_eof && !foreground.eof()) return false;
                            command_eof = true;
                        } else if (!command_eof) {
                            if (pty_active && byte == 13) byte = 10;
                            if (!foreground.input(&byte, 1)) return false;
                        }
                        continue;
                    }
                    if (pty_active) {
                        auto& editor = terminal_input.editor;
                        TerminalOutput output(stream, transport, remote, window, max_packet, deadline, pending_output);
                        const auto action = terminal_input.feed(input.data[i]);
                        if (action == TerminalAction::Exit) { finish = true; break; }
                        if (action == TerminalAction::Submit) {
                            if (!output.write("\r\n")) return false;
                            editor.remember();
                            if (Shell::equals(editor.text(), editor.size(), "exit")) {
                                shell_status = 0;
                                finish = true;
                                break;
                            }
                            if (Shell::equals(editor.text(), editor.size(), "clear")) {
                                output.write("\x1b[2J\x1b[H");
                                shell_status = 0;
                            } else if (is_builtin(editor.text())) {
                                if (!terminal_worker.execute(editor.text(), TerminalOutput::worker_line_callback, &output, shell_status)) return false;
                            } else {
                                if (!foreground.start(terminal_worker.endpoint(), editor.text())) return false;
                                command_deadline = UserABI::ticks() + 30000u;
                                command_eof = false;
                            }
                            editor.clear();
                            if (!foreground.active()) output.write(YUANXIANGOS_PRODUCT_SHELL_PROMPT);
                        } else if (action == TerminalAction::Cancel) {
                            output.write("^C\r\n" YUANXIANGOS_PRODUCT_SHELL_PROMPT);
                        } else if (action == TerminalAction::Clear || action == TerminalAction::Redraw) {
                            if (action == TerminalAction::Clear) output.write("\x1b[2J\x1b[H");
                            output.write("\r\x1b[2K" YUANXIANGOS_PRODUCT_SHELL_PROMPT);
                            const unsigned width = terminal_columns - 10;
                            const unsigned begin = editor.cursor() >= width ? editor.cursor() - width + 1 : 0;
                            char visible[129] = {};
                            unsigned shown = 0;
                            while (shown < width && begin + shown < editor.size()) {
                                visible[shown] = editor.text()[begin + shown];
                                ++shown;
                            }
                            output.write(visible);
                            const unsigned cursor = editor.cursor() - begin;
                            if (shown > cursor) {
                                char sequence[24] = {};
                                uint32_t offset = 0;
                                Shell::append(sequence, offset, "\x1b[");
                                Shell::decimal(sequence, offset, shown - cursor);
                                Shell::append(sequence, offset, "D");
                                sequence[offset] = 0;
                                output.write(sequence);
                            }
                        }
                        if (!output.good()) return false;
                        continue;
                    }
                    const auto state = shell_input.feed(input.data[i]);
                    if (state == InputResult::Pending) continue;
                    if (state == InputResult::Exit) { finish = true; break; }

                    View output = {};
                    if (state == InputResult::Command) {
                        const View command = {reinterpret_cast<const uint8_t*>(shell_input.command()), shell_input.size()};
                        if (equal_text(command, "exit")) { finish = true; break; }
                        char command_text[129]{};
                        for (uint32_t j = 0; j < command.size; ++j)
                            command_text[j] = static_cast<char>(command.data[j]);
                        if (is_builtin(command_text)) {
                            TerminalOutput response(stream, transport, remote, window, max_packet, deadline, pending_output);
                            if (!terminal_worker.execute(command_text, TerminalOutput::worker_raw_callback, &response, shell_status)) return false;
                            shell_input.clear();
                            continue;
                        }
                        if (!foreground.start(terminal_worker.endpoint(), command_text)) return false;
                        command_deadline = UserABI::ticks() + 30000u;
                        command_eof = false;
                        shell_input.clear();
                        continue;
                    } else {
                        shell_status = 2;
                        output = text_view("Invalid command input.\n");
                    }
                    shell_input.clear();
                    if (output.size > window || output.size > max_packet) return false;
                    Writer data(buffer, sizeof(buffer));
                    if (!data.byte(94) || !data.uint32(remote) || !data.string(output) || !stream.send_packet(transport, data.result(), deadline)) return false;
                    window -= output.size;
                }
                if (!finish && input.size) {
                    Writer adjust(buffer, sizeof(buffer));
                    if (!adjust.byte(93) || !adjust.uint32(remote) || !adjust.uint32(input.size) || !stream.send_packet(transport, adjust.result(), deadline)) return false;
                    receive_credit += input.size;
                }
            }
            if (!finish) continue;
            if (pty_active) {
                // Drain queued output before sending exit-status, EOF and close.
                const uint32_t drain_deadline = UserABI::ticks() + 1000u;
                for (unsigned attempt = 0; !pending_output.empty() && attempt < 256; ++attempt) {
                    TerminalOutput output(stream, transport, remote, window, max_packet, drain_deadline, pending_output);
                    if (!output.flush()) return false;
                    if (pending_output.empty()) break;
                    View adjustment = {};
                    if (!stream.receive_packet(transport, adjustment, drain_deadline)) return false;
                    Reader credit(adjustment);
                    uint8_t code = 0;
                    uint32_t channel = 0, increase = 0;
                    if (!credit.byte(code) || !credit.uint32(channel) || channel != LocalChannel) return false;
                    if (code == 97) return credit.done() && send_control(stream, transport, 97, remote, drain_deadline);
                    if (code == 96 && credit.done()) continue;
                    if (code != 93 || !credit.uint32(increase) || !credit.done() || increase > UINT32_MAX - window) return false;
                    window += increase;
                }
                if (!pending_output.empty()) return false;
                deadline = drain_deadline;
            }
            shell_input.clear();
            Writer status_packet(buffer, sizeof(buffer));
            if (!status_packet.byte(98) || !status_packet.uint32(remote) || !status_packet.text("exit-status") || !status_packet.boolean(false) || !status_packet.uint32(shell_status) || !stream.send_packet(transport, status_packet.result(), deadline)) return false;
            if (!send_control(stream, transport, 96, remote, deadline) || !send_control(stream, transport, 97, remote, deadline)) return false;
            for (unsigned remaining = 0; remaining != 16; ++remaining) {
                if (!stream.receive_packet(transport, message, deadline)) return false;
                Reader closing(message);
                uint8_t code = 0;
                uint32_t channel = 0;
                if (!closing.byte(code) || !closing.uint32(channel) || channel != LocalChannel) return false;
                if (code == 97) return closing.done();
                if (code == 96 && closing.done()) continue;
                if (code == 93) { uint32_t increase = 0; if (closing.uint32(increase) && closing.done()) continue; }
                return false;
            }
            return false;
        }
        if (type != 98) return false;
        View request = {}; bool reply = false;
        if (!reader.string(request, 128) || !reader.boolean(reply)) return false;
        if (equal_text(request, "pty-req")) {
            View terminal = {}, modes = {};
            uint32_t columns = 0, rows = 0, pixel_width = 0, pixel_height = 0;
            if (!reader.string(terminal, 64) || !reader.uint32(columns) || !reader.uint32(rows) || !reader.uint32(pixel_width) || !reader.uint32(pixel_height) || !reader.string(modes, 1024) || !reader.done()) return false;
            const bool accepted = !shell_active && !pty_active && columns <= 512 && rows <= 256;
            if (columns < 20) columns = 80;
            if (rows == 0) rows = 24;
            if (accepted) {
                pty_active = true;
                terminal_columns = columns;
                terminal_rows = rows;
            }
            if (reply && !send_control(stream, transport, accepted ? 99 : 100, remote, deadline)) return false;
            continue;
        }
        if (equal_text(request, "window-change")) {
            uint32_t columns = 0, rows = 0, pixel_width = 0, pixel_height = 0;
            if (!reader.uint32(columns) || !reader.uint32(rows) || !reader.uint32(pixel_width) || !reader.uint32(pixel_height) || !reader.done()) return false;
            const bool accepted = pty_active && columns >= 20 && columns <= 512 && rows >= 1 && rows <= 256 &&
                (!terminal_worker.connected() || terminal_worker.resize(columns, rows));
            if (accepted) {
                terminal_columns = columns;
                terminal_rows = rows;
            }
            if (reply && !send_control(stream, transport, accepted ? 99 : 100, remote, deadline)) return false;
            continue;
        }
        if (equal_text(request, "shell") && !shell_active) {
            if (!reader.done()) return false;
            if (!terminal_worker.connect() ||
                (pty_active && !terminal_worker.resize(terminal_columns, terminal_rows))) {
                terminal_worker.close();
                if (reply && !send_control(stream, transport, 100, remote, deadline)) return false;
                continue;
            }
            if (reply && !send_control(stream, transport, 99, remote, deadline)) return false;
            shell_active = true;
            if (pty_active) {
                TerminalOutput output(stream, transport, remote, window, max_packet, deadline, pending_output);
                if (!output.write("Welcome to " YUANXIANGOS_PRODUCT_RELEASE "\r\n" YUANXIANGOS_PRODUCT_NAME " Terminal (gsh)\r\nType help to list available commands.\r\n" YUANXIANGOS_PRODUCT_SHELL_PROMPT)) return false;
            }
            continue;
        }
        if (shell_active || !equal_text(request, "exec")) {
            if (reply && !send_control(stream, transport, 100, remote, deadline)) return false;
            continue;
        }
        View command = {};
        if (!reader.string(command, 128) || !reader.done()) return false;
        // Standalone exec must not create session-scoped background jobs.
        // Exec uses the same command implementation as the interactive terminal.
        // Keep an independent session and preserve raw LF output for scripts.
        char command_text[129] = {};
        for (uint32_t i = 0; i < command.size; ++i) {
            if (!command.data[i]) return false;
            command_text[i] = static_cast<char>(command.data[i]);
        }
        if (is_background_command(command_text)) {
            if (reply && !send_control(stream, transport, 99, remote, deadline)) return false;
            Writer status_packet(buffer, sizeof(buffer));
            if (!status_packet.byte(98) || !status_packet.uint32(remote) ||
                !status_packet.text("exit-status") || !status_packet.boolean(false) ||
                !status_packet.uint32(126) || !stream.send_packet(transport, status_packet.result(), deadline)) return false;
            return send_control(stream, transport, 96, remote, deadline) &&
                   send_control(stream, transport, 97, remote, deadline);
        }
        if (!terminal_worker.connect()) {
            if (reply && !send_control(stream, transport, 100, remote, deadline)) return false;
            continue;
        }
        if (reply && !send_control(stream, transport, 99, remote, deadline)) return false;
        if (!foreground.start(terminal_worker.endpoint(), command_text)) return false;
        exec_active = true;
        command_eof = false;
        channel_eof = false;
        command_deadline = UserABI::ticks() + 30000u;
        continue;
    }
    return false;
}

}
