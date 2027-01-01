#include "../loader/elf64.h"
#include "user_probe_test.h"
#include "../graphics/boot_presentation_checkpoint.h"
#if defined(YUANXIANGOS_SERVICE_MANAGER) && defined(__x86_64__)
#include "startup_probe.h"
#include "stdio_probe.h"
#endif
#include "file_view_probe.h"
#include "tty_probe.h"
#include "gui_wait_probe.h"
#include "timer_wait_probe.h"
#include "shell_worker_identity_probe.h"
#include "shell_worker_wait_probe.h"
#include "process.h"
#include "../fs.h"
#if defined(YUANXIANGOS_SERVICE_MANAGER)
#include "../vfs/vfs.h"
#endif
#include "../loader/user_elf_loader.h"
#include "../memory/physical_memory.h"
#include "../port.h"

namespace YuanxiangOS {
namespace Process {
namespace {

void serial_char(char ch) {
    for (uint32_t i = 0; i < 100000u; ++i) {
        if (inb(0x3FD) & 0x20u) {
            outb(0x3F8, static_cast<uint8_t>(ch));
            return;
        }
    }
}

void serial_text(const char* text) {
    while (*text) serial_char(*text++);
}

void serial_hex(uintptr_t value) {
    const char* digits = "0123456789ABCDEF";
    for (int shift = sizeof(uintptr_t) * 8 - 4; shift >= 0; shift -= 4)
        serial_char(digits[(value >> shift) & 15u]);
}

bool equal_pages(const Memory::PhysicalMemoryStats& a,
                 const Memory::PhysicalMemoryStats& b) {
    return a.total_pages == b.total_pages &&
           a.free_pages == b.free_pages &&
           a.reserved_pages == b.reserved_pages &&
           a.allocated_pages == b.allocated_pages;
}

bool finished(const ProcessInfo& info) {
    return info.state == State::Exited || info.state == State::Faulted;
}

void report(const ProcessInfo& info) {
    serial_text("\r\n[USERELF] pid=0x"); serial_hex(info.pid);
    serial_text(" state=0x"); serial_hex(static_cast<uint32_t>(info.state));
    serial_text(" exit=0x"); serial_hex(info.exit_code);
    serial_text(" fault=0x"); serial_hex(info.fault_vector);
    serial_text(" address=0x"); serial_hex(info.fault_address);
    serial_text(" dispatches=0x"); serial_hex(info.dispatches);
    serial_text("\r\n");
}

}

bool run_user_probe_test() {
    if (!Manager::ready()) return false;
#if defined(YUANXIANGOS_SERVICE_MANAGER) && defined(__x86_64__)
    if (FS::find("/Applications/StartupProbe.xap")) {
        const bool startup_ok = StartupProbe::run();
        serial_text(startup_ok ? "[STARTUP-ABI] RING3 ARGUMENT ENVIRONMENT EXIT RECLAIM PASS\r\n" :
                                 "[STARTUP-ABI] RING3 TEST FAILED\r\n");
        if (!startup_ok) return false;
    }
    if (FS::find("/Applications/StdioProbe.xap")) {
        const bool stdio_ok = StdioProbe::run();
        serial_text(stdio_ok ? "[STDIO] RING3 STREAM WAIT PARTIAL EOF RECLAIM PASS\r\n" :
                               "[STDIO] RING3 TEST FAILED\r\n");
        if (!stdio_ok) return false;
        const bool fault_ok = StdioProbe::lifecycle('F');
        serial_text(fault_ok ? "[STDIO] RING3 FAULT CLEANUP PASS\r\n" : "[STDIO] FAULT CLEANUP FAILED\r\n");
        if (!fault_ok) return false;
        const bool cancel_ok = StdioProbe::lifecycle('K');
        serial_text(cancel_ok ? "[STDIO] BLOCKED TERMINATION RECLAIM PASS\r\n" : "[STDIO] BLOCKED TERMINATION FAILED\r\n");
        if (!cancel_ok) return false;
        const bool timeout_ok = StdioProbe::lifecycle('T');
        serial_text(timeout_ok ? "[STDIO] REAL TIMEOUT RECLAIM PASS\r\n" : "[STDIO] TIMEOUT FAILED\r\n");
        if (!timeout_ok) return false;
    }
#endif
    FS::Handle file = {};
    if (!FS::open("/Applications/UserProbe.xap", &file)) {
        serial_text("[USERELF] FILE TEST SKIPPED: UserProbe absent\r\n");
        return true;
    }
    if (!file.entry || !file.entry->data) return false;
    ELF64::Header header = {};
    if (FS::read(&file, &header, sizeof(header)) != sizeof(header)) return false;
    if (header.type != 2u || header.entry != UserImageBase) return false;
    Loader::UserLoadPlan plan = {};
    if (!Loader::UserElfLoader::validate(file.entry->data, file.entry->size, plan)) return false;
    serial_text("[USERELF] FILE OPEN /Applications/UserProbe.xap\r\n");
    BootPresentation::checkpoint("Checking native application execution");

    const auto baseline = Memory::PhysicalMemory::stats();
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    Vfs::MountInfo root_before{};
    if (!Vfs::inspect_mount(1, root_before)) return false;
#endif
    // Invalid executable input must not allocate process resources.
    if (Manager::create_elf_process(file.entry->data, 51u)) return false;
    if (!equal_pages(baseline, Memory::PhysicalMemory::stats())) return false;

    const uint32_t a = Manager::create_elf_process(file.entry->data, file.entry->size);
    const uint32_t b = Manager::create_elf_process(file.entry->data, file.entry->size);
    bool ok = a && b && a != b;
    ProcessInfo ai = {}, bi = {};
    if (ok) {
        for (uint32_t i = 0; i < 256u; ++i) {
            if (!Manager::inspect(a, ai) || !Manager::inspect(b, bi)) {
                ok = false;
                break;
            }
            if (finished(ai) && finished(bi)) break;
            if (!Manager::dispatch_one()) {
                ok = false;
                break;
            }
            BootPresentation::checkpoint();
        }
        if (!Manager::inspect(a, ai) || !Manager::inspect(b, bi)) ok = false;
        report(ai);
        report(bi);
        if (ai.state != State::Exited || bi.state != State::Exited ||
            ai.exit_code != 0 || bi.exit_code != 0 ||
            ai.dispatches < 2 || bi.dispatches < 2) ok = false;
    }
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    Vfs::MountInfo root_pending{};
    if (!Vfs::inspect_mount(root_before.id, root_pending) ||
        root_pending.open_files != root_before.open_files + 4u) ok = false;
#endif
    if (a) {
        if (!Manager::terminate(a, 0xFFFFFFFFu) || !Manager::reap(a)) ok = false;
    }
    if (b) {
        if (!Manager::terminate(b, 0xFFFFFFFFu) || !Manager::reap(b)) ok = false;
    }
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    Vfs::MountInfo root_after{};
    if (!Vfs::inspect_mount(root_before.id, root_after) ||
        root_after.open_files != root_before.open_files) ok = false;
    if (ok) serial_text("[FILE-DESCRIPTOR] PROCESS REAP PASS\r\n");

#if defined(__x86_64__)
    if (ok) {
        BootPresentation::checkpoint("Checking application file isolation");
        const bool restricted = FileViewProbe::run(true);
        BootPresentation::checkpoint();
        const bool unrestricted = FileViewProbe::run(false);
        BootPresentation::checkpoint();
        ok = restricted && unrestricted && equal_pages(baseline, Memory::PhysicalMemory::stats());
        serial_text(ok ? "[FILE-VIEW] RING3 PATH ISOLATION AND REAP PASS\r\n" :
                         "[FILE-VIEW] TEST FAILED\r\n");
    }
    if (ok) {
        BootPresentation::checkpoint("Checking terminal interfaces");
        ok = TtyProbe::run() && equal_pages(baseline, Memory::PhysicalMemory::stats());
        serial_text(ok ? "[TTY] RING3 ABI AND LIFECYCLE PASS\r\n" :
                         "[TTY] INTEGRATION TEST FAILED\r\n");
    }
    if (ok) {
        BootPresentation::checkpoint("Checking application event delivery");
        ok=GuiWaitProbe::run() && equal_pages(baseline,Memory::PhysicalMemory::stats());
        serial_text(ok ? "[GUIIPC] RING3 EVENT WAIT AND GENERATION RECLAIM PASS\r\n" :
                         "[GUIIPC] EVENT WAIT TEST FAILED\r\n");
    }
    if (ok) {
        BootPresentation::checkpoint("Checking application timer waits");
        ok=TimerWaitProbe::run() && equal_pages(baseline,Memory::PhysicalMemory::stats());
        serial_text(ok ? "[TIMER-WAIT] RING3 DEADLINE CANCELLATION AND RECLAIM PASS\r\n" :
                         "[TIMER-WAIT] INTEGRATION TEST FAILED\r\n");
    }
    if (ok && FS::find("/Applications/ShellWorker.xap")) {
        BootPresentation::checkpoint("Checking command execution identity");
        ok = ShellWorkerIdentityProbe::run() && equal_pages(baseline, Memory::PhysicalMemory::stats());
        const auto* worker = FS::find("/Applications/ShellWorker.xap");
        const bool trusted = worker && ShellWorker::verify_image(worker->data, worker->size);
        serial_text(!ok ? "[TTY] SHELL WORKER IDENTITY SELF TEST FAILED\r\n" :
            trusted ? "[TTY] SHELL WORKER IDENTITY SELF TEST PASS\r\n" :
                      "[TTY] UNTRUSTED SHELL WORKER LAUNCH REJECTED PASS\r\n");
        if (ok && trusted) {
            BootPresentation::checkpoint("Checking command execution lifecycle");
            ok=ShellWorkerWaitProbe::run() && equal_pages(baseline,Memory::PhysicalMemory::stats());
            serial_text(ok ? "[WORKER] RING3 WAIT COMPLETION CANCELLATION AND RECLAIM PASS\r\n" :
                             "[WORKER] WAIT LIFECYCLE TEST FAILED\r\n");
        }
    }
#endif

    // Native CPL3 fixture: open README through syscall 54, yield while
    // retaining the descriptor, then execute UD2 on the next dispatch.
    // RIP-relative LEA targets the zero-padded 128-byte path at offset 32.
    uint8_t lifecycle_program[160] = {
        0x48,0x8d,0x1d,0x19,0x00,0x00,0x00,
        0xb9,0x80,0x00,0x00,0x00,
        0x31,0xd2,0x31,0xf6,0x31,0xff,
        0xb8,0x36,0x00,0x00,0x00,0xcd,0x80,
        0x31,0xc0,0xcd,0x80,0x0f,0x0b,0x90
    };
    constexpr char lifecycle_path[] = "/README.TXT";
    for (uint32_t i = 0; i < sizeof(lifecycle_path); ++i)
        lifecycle_program[32 + i] = lifecycle_path[i];
    for (uint32_t scenario = 0; ok && scenario < 2; ++scenario) {
        const uint32_t pid = Manager::create_test_process(lifecycle_program, sizeof(lifecycle_program));
        if (!pid) { ok = false; break; }
        ProcessInfo state{};
        Vfs::MountInfo references{};
        bool passed = false;
        for (uint32_t attempt = 0; attempt < 32; ++attempt) {
            if (!Manager::dispatch_one() || !Manager::inspect(pid, state)) break;
            if (state.state == State::Ready && state.reason == StopReason::Yield) {
                passed = Vfs::inspect_mount(root_before.id, references) &&
                    references.open_files == root_before.open_files + 1u;
                break;
            }
            if (finished(state)) break;
        }
        if (passed && scenario == 0) {
            // Fault must be generated by actual user-mode UD2 execution.
            passed = false;
            for (uint32_t attempt = 0; attempt < 32; ++attempt) {
                if (!Manager::dispatch_one() || !Manager::inspect(pid, state)) break;
                if (finished(state)) {
                    passed = state.state == State::Faulted && state.fault_vector == 6;
                    break;
                }
            }
        } else if (passed) {
            passed = Manager::terminate(pid, 123) && Manager::inspect(pid, state) &&
                state.state == State::Exited && state.exit_code == 123;
        }
        // The reference must still belong to the process until reap.
        if (!Vfs::inspect_mount(root_before.id, references) ||
            references.open_files != root_before.open_files + 1u) passed = false;
        const bool terminated = Manager::terminate(pid, 255);
        const bool reclaimed = Manager::reap(pid);
        if (!terminated || !reclaimed || Manager::inspect(pid, state)) passed = false;
        if (!Vfs::inspect_mount(root_before.id, references) ||
            references.open_files != root_before.open_files) passed = false;
        if (!equal_pages(baseline, Memory::PhysicalMemory::stats())) passed = false;
        if (passed) serial_text(scenario == 0 ?
            "[FILE-DESCRIPTOR] FAULT REAP PASS\r\n" :
            "[FILE-DESCRIPTOR] TERMINATION REAP PASS\r\n");
        else ok = false;
    }
#endif
    if (!equal_pages(baseline, Memory::PhysicalMemory::stats())) ok = false;
    if (Memory::VirtualMemory::active_directory() != Memory::VirtualMemory::kernel_directory()) ok = false;
    if (Manager::current_pid()) ok = false;
    serial_text(ok ? "[USERELF] FILE EXECUTION PASS\r\n" : "[USERELF] FILE EXECUTION FAILED\r\n");
    return ok;
}

}
}
