#include "runtime_probe.h"
#include "../loader/supervised_manifest.h"
#if defined(__x86_64__)
#include "../platform/pci_inventory_probe.h"
#endif
#include "../boot/boot_info.h"
#include "../fs.h"
#include "../process/process.h"
#include "../process/execution_manager.h"
#include "../port.h"

namespace YuanxiangOS::Runtime::Probe {
namespace {
bool probe_completed_successfully = false;
uint32_t pids[2] = {};
uint32_t iterations = 0;
bool active = false;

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

bool requested() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2))) return false;
    const char* cursor = reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline));
    constexpr char option[] = "yuanxiangos.runtime_probe=1";
    unsigned matches = 0;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (*cursor) {
        while (space(*cursor)) ++cursor;
        if (!*cursor) break;
        const char* token = cursor;
        unsigned length = 0;
        while (*cursor && !space(*cursor)) { ++cursor; ++length; }
        if (length != sizeof(option) - 1) continue;
        unsigned i = 0;
        while (i < length && token[i] == option[i]) ++i;
        if (i == length) ++matches;
    }
    return matches == 1;
}

void finish(bool passed) {
    for (auto& pid : pids) {
        if (!pid) continue;
        Process::ProcessInfo info = {};
        if (!Process::Manager::inspect(pid, info)) passed = false;
        if (!Process::ExecutionManager::cancel(pid, 255)) passed = false;
        if (Process::Manager::inspect(pid, info)) passed = false;
        pid = 0;
    }
    active = false;
    probe_completed_successfully = passed;
    log(passed ? "[RUNTIME-PROBE] PASS BACKGROUND EXECUTION AND REAP\r\n" : "[RUNTIME-PROBE] FAIL BACKGROUND EXECUTION OR REAP\r\n");
}
}

bool passed() { return probe_completed_successfully; }

void initialize() {
    probe_completed_successfully = false;
    if (!requested()) return;
#if defined(__x86_64__)
    if (!Platform::PCIInventoryProbe::run()) {
        log("[PCI-INVENTORY-PROBE] FAIL\r\n");
        return;
    }
    log("[PCI-INVENTORY-PROBE] THREE READ ONLY RESCANS PASS\r\n");
#endif
    const auto* image = FS::find("/Applications/UserProbe.xap");
    if (!image || image->is_directory || !image->data || !image->size) {
        log("[RUNTIME-PROBE] FAIL MISSING EXECUTABLE\r\n");
        return;
    }
    if (!Loader::validate_supervised_manifest(image->data, image->size,
            200u, UserABI::ApplicationType::Diagnostic)) {
        log("[RUNTIME-PROBE] FAIL MANIFEST REJECTED\r\n");
        return;
    }
    iterations = 0;
    active = true;
    for (auto& pid : pids) {
        if (Process::ExecutionManager::prepare_supervised(*image, 200u,
                UserABI::ApplicationType::Diagnostic, pid) != Result::Ok) {
            finish(false); return;
        }
    }
    for (auto pid : pids) {
        if (!Process::ExecutionManager::commit(pid)) { finish(false); return; }
    }
    log("[RUNTIME-PROBE] START TWO BACKGROUND PROCESSES\r\n");
}

void poll() {
    if (!active) return;
    bool complete = true;
    for (auto pid : pids) {
        Process::ProcessInfo info = {};
        if (!Process::Manager::inspect(pid, info) || info.state == Process::State::Faulted) {
            finish(false);
            return;
        }
        if (info.state == Process::State::Exited) {
            if (info.exit_code != 0) { finish(false); return; }
        } else {
            complete = false;
        }
    }
    if (complete) finish(true);
    else if (++iterations >= 2048u) finish(false);
}
}
