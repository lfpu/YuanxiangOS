#include <yuanxiangos/background_jobs.h>
#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(110, "Shell Worker", Internal, InternalMode);
#include <yuanxiangos/shell_session.h>
#include <yuanxiangos/shell_worker.h>
#include <yuanxiangos/tty_stream.h>
#include "cli_execution.h"

namespace U = YuanxiangOS::UserABI;
namespace T = YuanxiangOS::UserABI::Tty;
namespace W = YuanxiangOS::ShellWorker;
namespace S = YuanxiangOS::Shell;

namespace {
struct OutputContext {
    T::Endpoint endpoint;
    uint32_t deadline;
    bool good;
};

bool send_frame(OutputContext& context, W::Type type, const void* data, uint32_t bytes) {
    if (!context.good) return false;
    uint8_t header[W::HeaderBytes]{};
    context.good = W::encode(header, type, bytes) &&
        T::write_all(context.endpoint, header, sizeof(header), context.deadline) &&
        T::write_all(context.endpoint, data, bytes, context.deadline);
    return context.good;
}

void output(void* opaque, const char* text) {
    auto& context = *static_cast<OutputContext*>(opaque);
    if (!text) { context.good = false; return; }
    while (*text && context.good) {
        uint32_t bytes = 0;
        while (bytes < W::MaxOutputBytes && text[bytes]) ++bytes;
        if (!send_frame(context, W::Type::Output, text, bytes)) return;
        text += bytes;
    }
}

void job_number(OutputContext& context, uint32_t value) {
    char text[11]{};
    uint32_t pos = 10;
    do { text[--pos] = static_cast<char>('0' + value % 10); value /= 10; } while (value);
    output(&context, text + pos);
}

bool job_name(const char* name, const char* expected) {
    return name && S::equals(name, S::length(name), expected);
}

bool job_command(S::BackgroundJobs& jobs, const char* command, const char* cwd,
                 OutputContext& context, uint32_t& status) {
    S::Pipeline plan{};
    if (plan.parse(command) != S::PipelineResult::Ok) return false;
    namespace P = U::Process;
    status = 0;
    if (plan.background) {
        P::LaunchRequest request{};
        request.version = P::LaunchVersion;
        request.struct_size = sizeof(request);
        for (uint32_t i = 0; i < sizeof(request.command) - 1 && command[i]; ++i) request.command[i] = command[i];
        for (uint32_t i = 0; i < sizeof(request.cwd) - 1 && cwd[i]; ++i) request.cwd[i] = cwd[i];
        const int32_t handle = jobs.launch(request);
        if (handle <= 0) { status = 126; output(&context, "Background job rejected.\n"); }
        else {
            output(&context, "[job "); job_number(context, static_cast<uint32_t>(handle));
            output(&context, " submitted]\n");
        }
        return true;
    }
    if (plan.count != 1 || plan.input_path.count || plan.output_path.count) return false;
    const auto& args = plan.stages[0];
    if (job_name(args.at(0), "collect-jobs")) {
        if (args.count != 1) { status = 2; return true; }
        jobs.poll([&](uint32_t handle, bool error_stream, const uint8_t* data, uint32_t bytes) {
            output(&context, "[job "); job_number(context, handle);
            output(&context, error_stream ? " stderr] " : " stdout] ");
            // Explicit textual collection command: escape non-printable bytes
            // rather than passing embedded NUL through the synchronous client.
            const char hex[] = "0123456789ABCDEF";
            char text[W::MaxOutputBytes + 1]{};
            uint32_t used = 0;
            for (uint32_t i = 0; i < bytes; ++i) {
                if (used + 4 > W::MaxOutputBytes) {
                    text[used] = 0; output(&context, text); used = 0;
                }
                const uint8_t c = data[i];
                if (c == 10 || c == 13 || c == 9 || (c >= 32 && c <= 126 && c != '\\')) text[used++] = static_cast<char>(c);
                else {
                    text[used++] = '\\'; text[used++] = 'x';
                    text[used++] = hex[c >> 4]; text[used++] = hex[c & 15];
                }
            }
            if (used) { text[used] = 0; output(&context, text); }
            output(&context, "\n");
            return context.good;
        }, [&](uint32_t handle, const P::LaunchInfo& info) {
            output(&context, "[job "); job_number(context, handle);
            output(&context, " finished, state "); job_number(context, info.state);
            output(&context, ", status "); job_number(context, info.exit_status);
            output(&context, "]\n");
        }, 128u);
        output(&context, jobs.active() ? "Background jobs pending.\n" : "No active background jobs.\n");
        return true;
    }
    if (job_name(args.at(0), "jobs")) {
        if (args.count != 1) { status = 2; return true; }
        if (!jobs.active()) output(&context, "No active background jobs.\n");
        jobs.visit([&](uint32_t handle, const P::LaunchInfo& info) {
            output(&context, "[job "); job_number(context, handle);
            P::LaunchInfo current = info;
            P::inspect(handle, current);
            output(&context, "] state "); job_number(context, current.state); output(&context, "\n");
        });
        return true;
    }
    if (job_name(args.at(0), "cancel-job")) {
        uint32_t handle = 0;
        bool valid = args.count == 2;
        if (valid) {
            const char* value = args.at(1);
            valid = value && value[0];
            for (uint32_t i = 0; valid && value[i]; ++i) {
                if (value[i] < '0' || value[i] > '9') { valid = false; break; }
                const uint32_t digit = static_cast<uint32_t>(value[i] - '0');
                if (handle > (0x7fffffffu - digit) / 10u) { valid = false; break; }
                handle = handle * 10u + digit;
            }
        }
        if (!valid || !handle) { status = 2; output(&context, "Usage: cancel-job JOB_ID\n"); }
        else if (jobs.cancel(handle) != 0) { status = 1; output(&context, "Job not found.\n"); }
        else output(&context, "Job cancellation requested.\n");
        return true;
    }
    return false;
}
bool builtin(const char* name) {
    const char* names[] = {"help", "version", "netstat", "uptime", "ls", "cd", "pwd", "cat", "ps", "free", "service", "server", "sshd", "logs", "clear", "exit"};
    for (const auto* value : names)
        if (S::equals(name, S::length(name), value)) return true;
    return false;
}

bool execute_cli(T::Endpoint endpoint, const char* command, const char* cwd, uint32_t& status) {
    W::CliExecution child;
    const int32_t launched = child.launch(command, cwd);
    if (launched <= 0) {
        status = 126;
        return true;
    }
    W::FrameReader reader;
    const uint32_t deadline = U::ticks() + 30000u;
    uint32_t frame_deadline = 0;
    bool complete = false;
    while (T::remaining_ticks(deadline) > 0) {
        T::EndpointInfo endpoint_info{};
        if (T::inspect(endpoint, endpoint_info) != 0 || !endpoint_info.peer_open) break;
        if (reader.partial() && T::remaining_ticks(frame_deadline) <= 0) break;
        for (unsigned attempt = 0; attempt < W::MaxFrameBytes; ++attempt) {
            if (reader.ready()) {
                const auto& frame = reader.header();
                if (frame.type == W::Type::Input) {
                    if (frame.bytes > child.input_available()) break;
                    if (!child.input(reader.data(), frame.bytes)) { child.release(); return false; }
                } else if (frame.type == W::Type::InputEof) child.eof();
                else if (frame.type == W::Type::Cancel) child.cancel();
                else { child.release(); return false; }
                reader.reset();
                continue;
            }
            uint8_t byte = 0;
            const int32_t n = T::read(endpoint, &byte, 1);
            if (n == U::WouldBlock) break;
            if (n != 1) { child.release(); return false; }
            if (!reader.partial()) frame_deadline = U::ticks() + W::IoTimeoutTicks;
            if (reader.feed(byte) == W::FrameReader::Result::Invalid) {
                child.release();
                return false;
            }
        }
        const auto sender = [endpoint](W::Type type, const void* data, uint32_t bytes) {
            OutputContext context{endpoint, U::ticks() + W::IoTimeoutTicks, true};
            return send_frame(context, type, data, bytes);
        };
        if (!child.poll(sender, complete, status)) break;
        if (complete) return !reader.partial() && !reader.ready();
        if (U::sleep_ticks(1) != 0) break;
    }
    child.release();
    return false;
}
[[noreturn]] void finish(T::Endpoint endpoint, uint32_t status) {
    T::close(endpoint);
    U::exit(status);
}
}

// Internal worker: no desktop manifest, no GUI or listening socket.
// RDI is configured only by trusted kernel launch policy.
extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start(uint32_t endpoint) {
    T::EndpointInfo info{};
    if (!endpoint || U::abi_version() != U::Version ||
        T::inspect(endpoint, info) != 0 || info.side != T::Slave || !info.peer_open)
        U::exit(200);
    S::Session session;
    S::BackgroundJobs jobs;
    for (;;) {
        // Idle workers sleep in the scheduler. An idle timeout is not a
        // session failure; a partially received frame has a separate budget.
        const int32_t events = T::wait(endpoint, T::Readable, T::MaxWaitTicks);
        if (events == T::TimedOut) continue;
        if (events <= 0) finish(endpoint, 201);
        if (T::inspect(endpoint, info) != 0) finish(endpoint, 202);
        if (!info.peer_open && !info.readable_bytes) finish(endpoint, 0);
        const uint32_t deadline = U::ticks() + W::IoTimeoutTicks;
        uint8_t header[W::HeaderBytes]{};
        W::Header frame{};
        if (!T::read_exact(endpoint, header, sizeof(header), deadline) ||
            !W::decode(header, frame) || frame.type != W::Type::Command)
            finish(endpoint, 203);
        char command[W::MaxCommandBytes + 1]{};
        if (!T::read_exact(endpoint, command, frame.bytes, deadline)) finish(endpoint, 204);
        for (uint32_t i = 0; i < frame.bytes; ++i)
            if (command[i] < 32 || command[i] > 126) finish(endpoint, 205);
        OutputContext context{endpoint, U::ticks() + W::IoTimeoutTicks, true};
        const bool exiting = S::equals(command, frame.bytes, "exit");
        uint32_t status = 0;
        S::Arguments args{};
        const auto parsed = args.parse(command);
        if (parsed == S::ParseResult::Empty || exiting) status = 0;
        else if (job_command(jobs, command, session.cwd(), context, status)) {}
        else if (parsed == S::ParseResult::UnsupportedOperator) {
            if (!execute_cli(endpoint, command, session.cwd(), status)) finish(endpoint, 207);
            context.deadline = U::ticks() + W::IoTimeoutTicks;
        }
        else if (parsed != S::ParseResult::Ok) {
            output(&context, "Invalid command syntax or unsupported operator.\n");
            status = 2;
        } else if (builtin(args.at(0))) {
            status = session.execute_line(command, output, &context);
            if (status == 0 && S::equals(command, S::length(command), "help")) {
                output(&context, "Background jobs: COMMAND & | jobs | collect-jobs | cancel-job JOB_ID\n");
                output(&context, "Management commands (deployment authorization required):\nservice list | status NAME | start NAME | stop NAME\nserver status\nlogs [source] [debug|info|warn|error]\n");
                output(&context, "Registered CLI applications:\n");
                for (uint32_t i = 0; i < U::Process::MaxCommands; ++i) {
                    U::Process::CommandInfo info{};
                    const int32_t result = U::Process::command_at(i, info);
                    if (result < 0) {
                        output(&context, "Application catalog unavailable or access denied.\n");
                        break;
                    }
                    if (result == 0) {
                        if (i == 0) output(&context, "No CLI applications installed.\n");
                        break;
                    }
                    if (result != 1) {
                        output(&context, "Invalid application catalog response.\n");
                        break;
                    }
                    output(&context, info.command);
                    for (uint32_t alias = 0; alias < info.alias_count && alias < 4; ++alias) {
                        output(&context, " / ");
                        output(&context, info.aliases[alias]);
                    }
                    output(&context, "\n");
                }
            }
        } else {
            if (!execute_cli(endpoint, command, session.cwd(), status)) finish(endpoint, 207);
            context.deadline = U::ticks() + W::IoTimeoutTicks;
        }
        uint8_t completion[4]{};
        W::encode_status(completion, status);
        if (!context.good || !send_frame(context, W::Type::Complete, completion, sizeof(completion)))
            finish(endpoint, 206);
        if (exiting) finish(endpoint, 0);
    }
}
