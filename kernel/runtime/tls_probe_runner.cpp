#include "tls_probe_runner.h"
#include "../loader/supervised_manifest.h"
#include "../process/process.h"
#include "../process/execution_manager.h"
#include "../fs.h"
#include "../port.h"

#if !defined(YUANXIANGOS_TLS_RUNTIME_PROBE)
#error TLS probe runner is restricted to isolated acceptance builds
#endif

namespace YuanxiangOS::Runtime::TLSProbe {
namespace {
using Process::Manager;
using Process::ProcessInfo;
using Process::State;
uint32_t pid = 0;
uint32_t started_at = 0;
bool attempted = false;
bool finished = false;

void log(const char* text) {
    while (*text) {
        for (unsigned attempt = 0; attempt < 10000u; ++attempt) {
            if (inb(0x3fd) & 0x20u) {
                outb(0x3f8, static_cast<uint8_t>(*text));
                break;
            }
        }
        ++text;
    }
}

void hex(uint32_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char text[9] = {};
    for (unsigned i = 0; i < 8; ++i)
        text[i] = digits[(value >> (28u - 4u * i)) & 15u];
    log(text);
}
}

void poll() {
    if (finished) return;
    if (!attempted) {
        attempted = true;
        log("[TLS-RUNTIME-FIXTURE] START\r\n");
        FS::Handle file = {};
        if (!FS::open("/Applications/TLSProbe.xap", &file) ||
            !file.entry || !file.entry->data) {
            log("[TLS-RUNTIME-FIXTURE] FAIL: application absent\r\n");
            finished = true;
            return;
        }
        if (!Loader::validate_supervised_manifest(file.entry->data, file.entry->size,
                210u, UserABI::ApplicationType::Diagnostic)) {
            log("[TLS-RUNTIME-FIXTURE] FAIL: manifest rejected\r\n");
            finished = true;
            return;
        }
        if (Process::ExecutionManager::prepare_supervised(*file.entry, 210u,
                UserABI::ApplicationType::Diagnostic, pid) != Result::Ok ||
            !Process::ExecutionManager::commit(pid)) {
            if (pid) Process::ExecutionManager::cancel(pid, 0xffffffffu);
            log("[TLS-RUNTIME-FIXTURE] FAIL: process creation\r\n");
            finished = true;
            return;
        }
        started_at = Manager::ticks();
        return;
    }
    ProcessInfo info = {};
    if (!Manager::inspect(pid, info)) {
        log("[TLS-RUNTIME-FIXTURE] FAIL: process missing\r\n");
        finished = true;
        return;
    }
    const bool exited = info.state == State::Exited || info.state == State::Faulted;
    if (!exited && Manager::ticks() - started_at < 3000u) return;
    const bool successful = info.state == State::Exited && info.exit_code == 0;
    const bool reaped = Process::ExecutionManager::cancel(pid, 0xffffffffu);
    ProcessInfo remaining = {};
    const bool removed = !Manager::inspect(pid, remaining);
    log("[TLS-RUNTIME-FIXTURE] exit="); hex(info.exit_code);
    log(" fault="); hex(info.fault_vector);
    log(" dispatches="); hex(info.dispatches);
    log("\r\n");
    log(successful && reaped && removed ?
        "[TLS-RUNTIME-FIXTURE] PASS\r\n" :
        "[TLS-RUNTIME-FIXTURE] FAIL\r\n");
    finished = true;
}
}
