#ifndef YUANXIANGOS_SHELL_WORKER_WAIT_PROBE_H
#define YUANXIANGOS_SHELL_WORKER_WAIT_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER)
#include "shell_worker.h"
#include "capabilities.h"
#include "tty_probe.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Process::ShellWorkerWaitProbe {
namespace {
namespace U=YuanxiangOS::UserABI;
using TtyProbe::Program;

inline void open(Program& program) {
    program.immediate(3,0);
    program.immediate(1,0);
    program.immediate(2,0);
    program.immediate(6,0);
    program.immediate(7,0);
    program.call(U::Call::ShellWorkerOpen);
}

inline bool scenario(uint32_t mode) {
    ShellWorker::poll();
    const auto memory=Memory::PhysicalMemory::stats();
    const auto workers=ShellWorker::statistics();
    const auto terminals=Tty::statistics();
    Program program{};
    open(program);
    if (mode==2) {
        program.expect(U::PermissionDenied,101);
    } else {
        // A successful open returns a positive master endpoint.
        program.byte(0x85); program.byte(0xc0);
        program.byte(0x7f); program.byte(14); program.exit(102);
        program.byte(0x41); program.byte(0x89); program.byte(0xc4);
        open(program);
        program.expect(U::Tty::Busy,103);
        program.arguments(0,0);
        program.immediate(1,0);
        program.call(U::Call::TtyClose);
        program.expect(0,104);
    }
    program.exit(0);
    if (!program.valid) return false;
    const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
    if (!pid) return false;
    bool ok=mode==2 || Manager::grant_capabilities(pid,Capability::ServiceInspect | Capability::ApplicationLaunch);
    ProcessInfo info{};
    if (ok && mode!=2) {
        bool blocked=false;
        for (uint32_t attempt=0;attempt<64;++attempt) {
            if (!Manager::dispatch_one() || !Manager::inspect(pid,info)) break;
            if (info.state==State::Blocked && info.reason==StopReason::ShellWorkerStart) {
                blocked=true;
                break;
            }
            if (info.state==State::Exited || info.state==State::Faulted) break;
        }
        const auto pending=ShellWorker::statistics();
        ok=blocked && pending.started==workers.started && pending.active==workers.active &&
            Tty::owner_endpoint_count(pid)==0;
    }
    // Mode 0 terminates the notified request before the BSP consumer runs.
    // Mode 1 completes the request and rejects a duplicate worker launch.
    // Mode 2 verifies that an unprivileged caller cannot arm a request.
    if (ok && mode!=0) {
        ok=TtyProbe::dispatch_until_stop(pid,info,false) &&
            info.state==State::Exited && info.exit_code==0;
    }
    const bool stopped=Manager::terminate(pid,123);
    const bool terminal=Manager::inspect(pid,info) && info.state==State::Exited;
    const bool status_ok=terminal && info.exit_code==(mode==0 ? 123u : 0u);
    const bool reaped=Manager::reap(pid);
    ShellWorker::poll();
    // Exercise the consumer after terminal cancellation and reclamation.
    Manager::dispatch_one();
    ShellWorker::poll();
    const auto after=Memory::PhysicalMemory::stats();
    const auto workers_after=ShellWorker::statistics();
    const auto terminals_after=Tty::statistics();
    const uint64_t expected=mode==1 ? 1u : 0u;
    ok=ok && stopped && status_ok && reaped && !Manager::inspect(pid,info) &&
        !Tty::owner_endpoint_count(pid) && workers_after.active==workers.active &&
        workers_after.started==workers.started+expected &&
        workers_after.reclaimed==workers.reclaimed+expected &&
        terminals_after.active_sessions==terminals.active_sessions &&
        terminals_after.active_endpoints==terminals.active_endpoints &&
        terminals_after.buffered_bytes==terminals.buffered_bytes &&
        after.allocated_pages==memory.allocated_pages && after.free_pages==memory.free_pages;
    if (!ok) TtyProbe::text(mode==0 ? "[WORKER] CANCEL FAILED\r\n" :
        mode==1 ? "[WORKER] COMPLETION FAILED\r\n" : "[WORKER] AUTHORIZATION FAILED\r\n");
    return ok;
}
}

inline bool run() {
    for (uint32_t round=0;round<MaxProcesses*2;++round) {
        if (!scenario(round%3u)) return false;
    }
    return true;
}
}
#endif
#endif
