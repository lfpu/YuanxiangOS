#ifndef YUANXIANGOS_PROCESS_SOCKET_WAIT_PROBE_H
#define YUANXIANGOS_PROCESS_SOCKET_WAIT_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_USE_LWIP)
#include "tty_probe.h"
#include "../net/lwip_port/socket_service.h"
#include "../memory/physical_memory.h"
#include "../../sdk/include/yuanxiangos/network.h"

namespace YuanxiangOS::Process::SocketWaitProbe {
namespace {
namespace U=YuanxiangOS::UserABI;
namespace N=U::Network;
namespace S=YuanxiangOS::Net::Sockets;
using TtyProbe::Program;

inline void socket_wait(Program& program,uint32_t duration) {
    program.arguments(0,duration);
    program.immediate(1,N::Readable);
    program.call(U::Call::SocketWait);
}

inline bool scenario(uint32_t mode,uint32_t& previous_pid) {
    const auto baseline=Memory::PhysicalMemory::stats();
    Program program{};
    program.call(U::Call::SocketOpen);
    program.byte(0x85); program.byte(0xc0);
    program.byte(0x7f); program.byte(14); program.exit(120);
    program.byte(0x41); program.byte(0x89); program.byte(0xc4);
    socket_wait(program,0); program.expect(0,121);
    socket_wait(program,60000);
    // Mode 1 closes the real endpoint while its owner is blocked.
    program.expect(U::PermissionDenied,122);
    program.arguments(0,0);
    program.call(U::Call::SocketEvents);
    program.expect(U::PermissionDenied,123);
    program.exit(0);
    if (!program.valid) return false;
    const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
    if (!pid) return false;
    ProcessInfo info{};
    bool blocked=false;
    for (uint32_t attempt=0;attempt<64;++attempt) {
        if (!Manager::dispatch_one() || !Manager::inspect(pid,info)) break;
        if (info.state==State::Blocked && info.reason==StopReason::NetworkWait) {
            blocked=true;
            break;
        }
        if (info.state==State::Exited || info.state==State::Faulted) break;
    }
    bool ok=blocked && pid>previous_pid && S::active_count(pid)==1;
    const uint32_t dispatches=info.dispatches;
    if (ok) {
        Manager::service_network_waiters();
        Manager::dispatch_one();
        ok=Manager::inspect(pid,info) && info.state==State::Blocked &&
            info.dispatches==dispatches && S::active_count(pid)==1;
    }
    if (ok && mode==1) {
        // Closing all owned endpoints publishes the old handle's terminal
        // hint. The scheduler must recheck readiness before completing.
        S::release_owner(pid);
        Manager::service_network_waiters();
        ok=S::active_count(pid)==0 && TtyProbe::dispatch_until_stop(pid,info,false) &&
            info.state==State::Exited && info.exit_code==0;
    }
    // Mode 0 cancels the still-blocked real SocketWait before endpoint reap.
    const bool stopped=Manager::terminate(pid,123);
    const bool terminal=Manager::inspect(pid,info) && info.state==State::Exited &&
        info.exit_code==(mode==0 ? 123u : 0u);
    const bool reaped=Manager::reap(pid);
    Manager::service_network_waiters();
    const auto after=Memory::PhysicalMemory::stats();
    previous_pid=pid;
    return ok && stopped && terminal && reaped && !Manager::inspect(pid,info) &&
        S::active_count(pid)==0 && after.allocated_pages==baseline.allocated_pages &&
        after.free_pages==baseline.free_pages;
}
}

inline bool run() {
    uint32_t previous_pid=0;
    for (uint32_t round=0;round<MaxProcesses*2;++round) {
        if (!scenario(round%2u,previous_pid)) {
            TtyProbe::text("[SOCKET-WAIT] LIFECYCLE FAILED\r\n");
            return false;
        }
    }
    return true;
}
}
#endif
#endif
