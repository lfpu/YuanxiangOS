#ifndef YUANXIANGOS_PROCESS_STARTUP_PROBE_H
#define YUANXIANGOS_PROCESS_STARTUP_PROBE_H

#include "execution_manager.h"
#include "startup_context.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Process::StartupProbe {

inline bool run() {
    constexpr uint32_t App = 300;
    const auto baseline = Memory::PhysicalMemory::stats();
    const uint32_t active = ExecutionManager::active_count();
    char argument[] = "hello world";
    const char* argv[] = {"startup-probe", argument, ""};
    const char* envp[] = {"PATH=/Applications", "EMPTY="};
    StartupRequest request{App, UserABI::CliMode, 3, argv, 2, envp,
                           "/Documents", 0, 0, 0, 0};
    uint32_t pid = 0;
    request.argc = 4;
    if (ExecutionManager::prepare(request, pid) != Result::InvalidArgument || pid) return false;
    request.argc = 3;
    request.cwd = "relative";
    if (ExecutionManager::prepare(request, pid) != Result::InvalidArgument || pid) return false;
    request.cwd = "/Documents";
    request.stdout_handle = 123;
    if (ExecutionManager::prepare(request, pid) != Result::InvalidArgument || pid) return false;
    request.stdout_handle = 0;
    if (ExecutionManager::active_count() != active) return false;
    const auto rejected = Memory::PhysicalMemory::stats();
    if (rejected.free_pages != baseline.free_pages || rejected.allocated_pages != baseline.allocated_pages) return false;

    if (ExecutionManager::prepare(request, pid) != Result::Ok || !pid) return false;
    ProcessInfo info{};
    bool ok = Manager::inspect(pid, info) && !info.dispatches && info.state == State::Ready;
    if (ok) ok = !Manager::configure_startup(pid, request);
    // Alter the kernel input after preparation: Ring3 must see the original copy.
    argument[0] = 'X';
    if (ok) ok = ExecutionManager::commit(pid);
    if (ok) ok = !ExecutionManager::commit(pid);
    if (ok) {
        for (uint32_t i = 0; i < 128; ++i) {
            if (!Manager::inspect(pid, info)) { ok = false; break; }
            if (info.state == State::Exited || info.state == State::Faulted) break;
            if (!Manager::dispatch_one()) { ok = false; break; }
        }
        ok = ok && Manager::inspect(pid, info) && info.state == State::Exited &&
             info.exit_code == 73 && info.dispatches >= 2;
    }
    if (ok) ok = ExecutionManager::reap(pid);
    if (!ok) {
        ExecutionManager::cancel(pid, 0xffffffffu);
        return false;
    }
    ExecutionManager::ExecutionInfo record{};
    const auto after = Memory::PhysicalMemory::stats();
    return !Manager::inspect(pid, info) && !ExecutionManager::inspect(pid, record) &&
           ExecutionManager::active_count() == active &&
           baseline.total_pages == after.total_pages &&
           baseline.free_pages == after.free_pages &&
           baseline.allocated_pages == after.allocated_pages &&
           baseline.reserved_pages == after.reserved_pages;
}

}
#endif
