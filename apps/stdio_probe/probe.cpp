#include <yuanxiangos/user_manifest.h>
#include <yuanxiangos/startup_view.h>
#include <yuanxiangos/stdio_stream.h>
#include <yuanxiangos/process.h>

using namespace YuanxiangOS::UserABI;
namespace S = YuanxiangOS::UserABI::Stdio;

YUANXIANGOS_USER_MANIFEST static const Manifest manifest = {
    ManifestMagic, ManifestVersion, sizeof(Manifest), Version,
    301, 0, 0, 0, 0, 0, "Stdio Probe", "",
    ApplicationType::Cli, CliMode, LaunchPolicy::MultipleInstances,
    1, 0, 0, "stdio-probe", {}
};

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start(const StartupContext* context) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    StartupView startup;
    if ((cs & 3u) != 3u || abi_version() != Version ||
        !startup.bind(context, StartupMaxBytes, manifest.app_id, CliMode) ||
        startup.argc() > manifest.max_arguments + 1) exit(1);
    if (context->stdin_handle != S::Stdin || context->stdout_handle != S::Stdout ||
        context->stderr_handle != S::Stderr) exit(2);
    if (context->argc == 2) {
        const char* scenario = startup.argument(1);
        if (!scenario || !scenario[0] || scenario[1]) exit(21);
        if (S::write(S::Stderr, "LIVE", 4) != 4) exit(22);
        if (scenario[0] == 'P' || scenario[0] == 'R' || scenario[0] == 'p' || scenario[0] == 'r') {
            char buffer[256]{};
            uint32_t remaining = 65536;
            for (;;) {
                uint32_t bytes = 0;
                if (scenario[0] == 'P' || scenario[0] == 'p') {
                    if (!remaining) break;
                    bytes = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
                    for (uint32_t i = 0; i < bytes; ++i) buffer[i] = static_cast<char>('A' + i % 26);
                    remaining -= bytes;
                } else {
                    const int32_t n = S::read(S::Stdin, buffer, sizeof(buffer));
                    if (n == WouldBlock) {
                        if (S::wait(S::Stdin, S::Readable | S::Hangup, 3000) < 0) exit(40);
                        continue;
                    }
                    if (n < 0) exit(41);
                    if (!n) break;
                    bytes = static_cast<uint32_t>(n);
                }
                const auto written = S::write_all(S::Stdout, buffer, bytes, 3000);
                if (written.status != 0) exit(42);
                if (written.transferred != bytes) exit(43);
            }
            exit(scenario[0] == 'p' || scenario[0] == 'r' ? 0 : scenario[0] == 'P' ? 81 : 82);
        }
        if (scenario[0] == 'I') {
            if (S::write(S::Stdout, "INPUT READY\n", 12) != 12) exit(30);
            uint32_t received = 0;
            const char expected[] = "abc\n";
            for (;;) {
                const int32_t events = S::wait(S::Stdin, S::Readable | S::Hangup, 3000);
                if (events < 0) exit(31);
                char input[8]{};
                const int32_t n = S::read(S::Stdin, input, sizeof(input));
                if (n == WouldBlock) continue;
                if (n < 0) exit(32);
                if (!n) break;
                for (int32_t i = 0; i < n; ++i) {
                    if (received >= sizeof(expected) - 1 || input[i] != expected[received++]) exit(33);
                }
            }
            if (received != sizeof(expected) - 1) exit(34);
            if (S::write(S::Stderr, "INPUT EOF PASS\n", 15) != 15) exit(35);
            const char marker[] = "[STDIO-INTERACTIVE] EXACT INPUT AND EOF PASS\r\n";
            if (write_log(marker, sizeof(marker) - 1) != sizeof(marker) - 1) exit(36);
            exit(76);
        }
        if (scenario[0] == 'L') {
            if (sleep_ticks(1200) != 0) exit(42);
            if (S::write(S::Stdout, "LONG WAIT PASS", 14) != 14) exit(43);
            exit(78);
        }
        if (scenario[0] == 'B' || scenario[0] == 'W') {
            const uint32_t rounds = scenario[0] == 'W' ? 12288u : 256u;
            char block[256];
            for (uint32_t i = 0; i < sizeof(block); ++i) block[i] = static_cast<char>('A' + i % 26);
            for (uint32_t round = 0; round < rounds; ++round) {
                for (uint32_t stream = S::Stdout; stream <= S::Stderr; ++stream) {
                    uint32_t offset = 0;
                    while (offset < sizeof(block)) {
                        const int32_t n = S::write(stream, block + offset, sizeof(block) - offset);
                        if (n == WouldBlock) {
                            if (S::wait(stream, S::Writable, 1000) < 0) exit(40);
                            continue;
                        }
                        if (n <= 0 || static_cast<uint32_t>(n) > sizeof(block) - offset) exit(41);
                        offset += static_cast<uint32_t>(n);
                    }
                }
            }
            exit(77);
        }
        if (scenario[0] == 'S') {
            namespace P = YuanxiangOS::UserABI::Process;
            P::LaunchRequest request{};
            request.version = P::LaunchVersion;
            request.struct_size = sizeof(request);
            const char command[] = "dual-probe";
            for (uint32_t i = 0; i < sizeof(command); ++i) request.command[i] = command[i];
            request.cwd[0] = '/';
            P::LaunchInfo info{};
            P::CommandInfo metadata{};
            // Ordinary CLI children must not inherit their shell owner's launch authority.
            if (P::submit(request) != PermissionDenied ||
                P::inspect(1, info) != PermissionDenied ||
                P::cancel(1) != PermissionDenied ||
                P::release(1) != PermissionDenied ||
                P::command_at(0, metadata) != PermissionDenied) exit(90);
            // PID values must not confer execution-control authority.
            if (P::cancel(pid()) != PermissionDenied) exit(91);
            char buffer[8]{};
            if (invoke(Call::StandardRead, 0x100000000ULL, reinterpret_cast<uintptr_t>(buffer), 1) != InvalidArgument ||
                invoke(Call::StandardWrite, 0x100000001ULL, reinterpret_cast<uintptr_t>(buffer), 1) != InvalidArgument ||
                invoke(Call::StandardClose, 0x100000001ULL) != InvalidArgument ||
                invoke(Call::StandardWait, S::Stdin, 0x100000001ULL, 0) != InvalidArgument ||
                invoke(Call::StandardWait, S::Stdin, S::Readable, 0x100000000ULL) != InvalidArgument) exit(92);
            if (invoke(Call::StandardWrite, S::Stdout, reinterpret_cast<uintptr_t>(buffer), 0x100000001ULL) != InvalidArgument ||
                invoke(Call::StandardWrite, S::Stdout, reinterpret_cast<uintptr_t>(buffer), 1, 1) != InvalidArgument ||
                invoke(Call::StandardWrite, S::Stdout, 0, 1) != BadAddress) exit(93);
            const char marker[] = "SDK SECURITY PASS\n";
            const auto result = S::write_all(S::Stdout, marker, sizeof(marker) - 1, 3000);
            if (result.status || result.transferred != sizeof(marker) - 1) exit(94);
            exit(0);
        }
        if (scenario[0] == 'F') {
            asm volatile("ud2");
            exit(23);
        }
        if (scenario[0] == 'J') {
            // Background cancellation fixture independent of stdin EOF.
            if (sleep_ticks(6000) != 0) exit(44);
            exit(83);
        }
        if (scenario[0] == 'K') {
            S::wait(S::Stdin, S::Readable, 30000);
            exit(24);
        }
        if (scenario[0] == 'T') {
            if (S::wait(S::Stdin, S::Readable, 3) != Tty::TimedOut) exit(25);
            if (S::wait(S::Stdin, S::Readable, 0) != WouldBlock) exit(26);
            if (S::write(S::Stdout, "TIMEOUT", 7) != 7) exit(27);
            exit(75);
        }
        exit(28);
    }
    char input[8]{};
    if (S::read(S::Stdout, input, 1) != S::InvalidDescriptor ||
        S::write(S::Stdin, "x", 1) != S::InvalidDescriptor ||
        S::wait(S::Stderr, S::Readable, 0) != S::InvalidDescriptor) exit(3);
    if (S::read(3, input, 1) != InvalidArgument ||
        invoke(Call::StandardRead, 0x100000000ULL, reinterpret_cast<uintptr_t>(input), 1) != InvalidArgument) exit(4);
    if (S::read(S::Stdin, input, sizeof(input)) != WouldBlock ||
        S::wait(S::Stdin, S::Readable, 0) != WouldBlock) exit(5);
    if (S::write(S::Stdout, "READY", 5) != 5) exit(6);
    const int32_t events = S::wait(S::Stdin, S::Readable, 1000);
    if (events < 0 || !(events & S::Readable)) exit(7);
    if (invoke(Call::StandardRead, S::Stdin, 0, 3) != BadAddress) exit(8);
    if (S::read(S::Stdin, input, sizeof(input)) != 3 ||
        input[0] != 'a' || input[1] != 'b' || input[2] != 'c') exit(9);
    if (invoke(Call::StandardWrite, S::Stdout, 0, 1) != BadAddress) exit(10);
    char block[S::TransferCapacity];
    for (uint32_t i = 0; i < sizeof(block); ++i) block[i] = 'Q';
    for (uint32_t i = 0; i < Tty::QueueCapacity / sizeof(block); ++i)
        if (S::write(S::Stdout, block, sizeof(block)) != sizeof(block)) exit(11);
    if (S::write(S::Stdout, block, 1) != WouldBlock) exit(12);
    if (S::write(S::Stderr, "FULL", 4) != 4) exit(13);
    const int32_t writable = S::wait(S::Stdout, S::Writable, 1000);
    if (writable < 0 || !(writable & S::Writable)) exit(14);
    if (S::write(S::Stdout, block, sizeof(block)) != 3) exit(15);
    if (S::write(S::Stderr, "PARTIAL", 7) != 7) exit(16);
    if (S::close(S::Stdout) != 0 || S::close(S::Stdout) != S::InvalidDescriptor ||
        S::write(S::Stdout, block, 1) != S::InvalidDescriptor) exit(17);
    const int32_t hangup = S::wait(S::Stdin, S::Readable | S::Hangup, 1000);
    if (hangup < 0 || !(hangup & S::Hangup)) exit(18);
    if (S::read(S::Stdin, input, sizeof(input)) != 0) exit(19);
    if (S::close(S::Stdin) != 0 || S::write(S::Stderr, "EOF", 3) != 3) exit(20);
    exit(74);
}
