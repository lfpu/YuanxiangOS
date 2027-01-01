#ifndef YUANXIANGOS_GUI_WAIT_PROBE_H
#define YUANXIANGOS_GUI_WAIT_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER)
#include "process.h"
#include "gui_ipc.h"
#include "tty_probe.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Process::GuiWaitProbe {
namespace {
namespace U=YuanxiangOS::UserABI;
using TtyProbe::Program;

inline Result query_window(const ApplicationContext& context,WindowInfo* info) {
    if (!info) return Result::InvalidArgument;
    *info={};
    info->handle=context.window;
    info->owner=context.instance;
    info->client_size={398,286};
    info->state=WindowState::Normal;
    info->focused=true;
    return Result::Ok;
}

inline const AppServices& services() {
    static const AppServices value={query_window,nullptr,nullptr,nullptr,
        nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr};
    return value;
}

inline bool dispatch_blocked(uint32_t pid,ProcessInfo& info) {
    for (uint32_t attempt=0;attempt<64;++attempt) {
        if (!Manager::dispatch_one() || !Manager::inspect(pid,info)) return false;
        if (info.state==State::Blocked && info.reason==StopReason::Blocked) return true;
        if (info.state==State::Exited || info.state==State::Faulted) return false;
    }
    return false;
}

inline void receive(Program& program,U::EventType type,uint32_t failure) {
    program.stack(3);
    program.immediate(1,sizeof(U::Event));
    program.call(U::Call::ReceiveEvent);
    program.expect(0,failure);
    program.expect_stack(0,static_cast<uint32_t>(type),failure+1);
}

inline bool scenario(uint32_t mode) {
    Program program{};
    program.call(U::Call::WaitEvent); program.expect(0,101);
    receive(program,U::EventType::Draw,102);
    program.call(U::Call::WaitEvent);
    if (mode==1) {
        program.expect(U::PermissionDenied,104);
    } else {
        program.expect(0,105);
        receive(program,U::EventType::KeyDown,106);
        program.call(U::Call::WaitEvent); program.expect(0,108);
        receive(program,U::EventType::Draw,109);
    }
    program.exit(0);
    if (!program.valid) return false;
    const auto before=Memory::PhysicalMemory::stats();
    const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
    if (!pid) return false;
    const ApplicationContext context{0xf001u,0xf002u,0xf003u,&services()};
    bool ok=GuiIPC::attach(pid,context);
    const uint64_t generation=GuiIPC::wait_generation(pid);
    ProcessInfo info{};
    if (ok) ok=generation && dispatch_blocked(pid,info);
    if (ok) {
        const uint32_t dispatches=info.dispatches;
        Manager::dispatch_one();
        ok=Manager::inspect(pid,info) && info.state==State::Blocked &&
            info.dispatches==dispatches && GuiIPC::wait_ready(pid,generation)==0;
    }
    if (ok && mode==1) {
        // Detach invalidates the registered attachment, not merely the
        // current window dimensions or queue contents.
        ok=GuiIPC::detach(pid) && GuiIPC::wait_generation(pid)==0 &&
            GuiIPC::wait_ready(pid,generation)==U::PermissionDenied;
    } else if (ok) {
        AppEvent event{};
        event.type=AppEventType::KeyDown;
        event.window=context.window;
        event.key=65;
        ok=GuiIPC::enqueue(pid,event);
        // Repeated hints must not allocate additional wait records.
        Manager::notify_gui_waiter(pid,generation);
        Manager::notify_gui_waiter(pid,generation);
        if (ok && mode==0) {
            ok=dispatch_blocked(pid,info);
            if (ok) {
                const uint32_t dispatches=info.dispatches;
                Manager::notify_gui_waiter(pid,generation+1);
                Manager::notify_gui_waiter(pid,generation);
                // The wrong-generation hint must not match. Even a matching
                // hint cannot wake the waiter without real resource readiness.
                Manager::dispatch_one();
                ok=Manager::inspect(pid,info) && info.state==State::Blocked &&
                    info.dispatches==dispatches && GuiIPC::request_frame(pid);
            }
        }
    }
    if (ok && mode!=2) {
        ok=TtyProbe::dispatch_until_stop(pid,info,false) &&
            info.state==State::Exited && info.exit_code==0;
    }
    // Mode 2 cancels a blocked waiter with a pending readiness hint.
    const bool stopped=Manager::terminate(pid,123);
    const bool terminal=Manager::inspect(pid,info) && info.state==State::Exited;
    const bool status_ok=terminal && info.exit_code==(mode==2 ? 123u : 0u);
    const bool reaped=Manager::reap(pid);
    if (!ok || !stopped || !status_ok || !reaped) {
        TtyProbe::text(mode==0 ? "[GUIIPC] READY WAKE SCENARIO FAILED\r\n" :
                       mode==1 ? "[GUIIPC] DETACH SCENARIO FAILED\r\n" :
                                 "[GUIIPC] BLOCKED TERMINATION SCENARIO FAILED\r\n");
    }
    Manager::notify_gui_waiter(pid,generation);
    const auto after=Memory::PhysicalMemory::stats();
    return ok && stopped && status_ok && reaped && !Manager::inspect(pid,info) &&
        !GuiIPC::wait_generation(pid) && before.allocated_pages==after.allocated_pages &&
        before.free_pages==after.free_pages;
}
}

inline bool run() {
    // Exceed process capacity to detect unreclaimed tasks or wait records.
    for (uint32_t round=0;round<MaxProcesses*2;++round) {
        if (!scenario(round%3u)) return false;
    }
    return true;
}
}
#endif
#endif
