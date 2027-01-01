#include "../../kernel/process/startup_context.h"
#include <yuanxiangos/startup_view.h>
#include <yuanxiangos/stdio_stream.h>
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::UserABI;
using namespace YuanxiangOS::Process;
namespace S = YuanxiangOS::UserABI::Stdio;

struct MockStream {
    mutable uint32_t clock = 0;
    mutable uint32_t calls = 0;
    mutable uint32_t waits = 0;
    uint32_t scenario = 0;
    uint32_t ticks() const { return clock; }
    int32_t write(uint32_t, const void*, uint32_t bytes) const {
        ++calls;
        if (scenario == 1 || calls == 2) return WouldBlock;
        if (scenario == 2) return Tty::PeerClosed;
        return bytes > 2 ? 2 : bytes;
    }
    int32_t read(uint32_t, void* data, uint32_t bytes) const {
        ++calls;
        if (calls == 1) return WouldBlock;
        if (calls == 2 && bytes >= 2) {
            std::memcpy(data, "AB", 2);
            return 2;
        }
        return 0;
    }
    int32_t wait(uint32_t, uint32_t events, uint32_t timeout) const {
        ++waits;
        if (scenario == 1) { clock += timeout; return Tty::TimedOut; }
        ++clock;
        return (events & S::Readable) ? S::Readable | S::Hangup : S::Writable;
    }
};

int main() {
    alignas(8) StartupImage image;
    const char* argv[] = {"demo", "hello world", ""};
    const char* envp[] = {"PATH=/Applications", "EMPTY="};
    StartupRequest request{302, CliMode, 3, argv, 2, envp, "/Documents", 0, 0, 1, 2};
    alignas(8) unsigned char mapped[StartupMaxBytes]{};
    assert(image.build(request, reinterpret_cast<uintptr_t>(mapped)));
    std::memcpy(mapped, image.data, image.used);
    auto* context = reinterpret_cast<StartupContext*>(mapped);
    StartupView view;
    assert(view.bind(context, sizeof(mapped), 302, GuiMode | CliMode));
    assert(view.valid() && view.mode() == CliMode && view.argc() == 3 && view.envc() == 2);
    assert(!std::strcmp(view.argument(1), "hello world"));
    assert(!std::strcmp(view.argument(2), ""));
    assert(!std::strcmp(view.environment(1), "EMPTY="));
    assert(!std::strcmp(view.cwd(), "/Documents"));
    assert(!view.argument(3) && !view.environment(2));
    std::puts("PASS: SDK startup argument, environment and cwd access");

    assert(!view.bind(context, sizeof(mapped), 303, CliMode));
    assert(!view.valid() && !view.argument(0));
    assert(!view.bind(context, sizeof(mapped), 302, GuiMode));
    assert(!view.bind(context, sizeof(StartupContext) - 1, 302, CliMode));
    assert(!view.bind(context, context->total_bytes - 1, 302, CliMode));
    const uint64_t saved = context->argv;
    context->argv = UINT64_MAX - 7;
    assert(!view.bind(context, sizeof(mapped), 302, CliMode));
    context->argv = saved;
    auto* entries = reinterpret_cast<uint64_t*>(context->argv);
    entries[context->argc] = saved;
    assert(!view.bind(context, sizeof(mapped), 302, CliMode));
    entries[context->argc] = 0;
    entries[1] = reinterpret_cast<uintptr_t>(mapped) + context->total_bytes;
    assert(!view.bind(context, sizeof(mapped), 302, CliMode));
    std::puts("PASS: SDK startup malformed context rejection");

    char data[8]{};
    MockStream partial;
    auto result = S::write_all(S::Stdout, "ABCDE", 5, 100, partial);
    assert(result.transferred == 5 && !result.status && !result.eof && partial.waits == 1);
    std::puts("PASS: SDK standard output partial transfer and readiness");
    MockStream input;
    result = S::read_exact(S::Stdin, data, 5, 100, input);
    assert(result.transferred == 2 && !result.status && result.eof && !std::memcmp(data, "AB", 2));
    std::puts("PASS: SDK buffered input with Hangup and EOF");
    MockStream blocked;
    blocked.scenario = 1;
    blocked.clock = UINT32_MAX - 5;
    result = S::write_all(S::Stdout, "A", 1, 10, blocked);
    assert(!result.transferred && result.status == Tty::TimedOut && blocked.waits == 1);
    std::puts("PASS: SDK absolute transfer budget across tick wrap");
    MockStream closed;
    closed.scenario = 2;
    result = S::write_all(S::Stdout, "A", 1, 100, closed);
    assert(!result.transferred && result.status == Tty::PeerClosed);
    result = S::write_all(S::Count, "A", 1, 100, closed);
    assert(result.status == InvalidArgument);
    result = S::read_exact(S::Stdin, nullptr, 1, 100, closed);
    assert(result.status == InvalidArgument);
    std::puts("PASS: SDK peer closure and invalid arguments");
    std::puts("[PASS] Unified SDK host acceptance 6/6");
}
