#include "../graphics/boot_presentation_checkpoint.h"
#ifndef YUANXIANGOS_PROCESS_TIMER_WAIT_PROBE_H
#define YUANXIANGOS_PROCESS_TIMER_WAIT_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER)
#include "tty_probe.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Process::TimerWaitProbe {
namespace {
namespace U=YuanxiangOS::UserABI;
using TtyProbe::Program;

inline void sleep(Program& program,uint64_t duration,uint32_t extra=0) {
    program.wide(3,duration);
    program.immediate(1,extra);
    program.immediate(2,0);
    program.immediate(6,0);
    program.immediate(7,0);
    program.call(U::Call::SleepTicks);
}

inline bool scenario(bool cancel) {
    constexpr uint32_t Delay=12;
    Program program{};
    sleep(program,0); program.expect(0,110);
    sleep(program,uint64_t(U::MaxSleepTicks)+1); program.expect(U::InvalidArgument,111);
    sleep(program,0x100000001ull); program.expect(U::InvalidArgument,112);
    sleep(program,0,1); program.expect(U::InvalidArgument,113);
    // Save the actual user-visible start tick in a preserved register.
    program.call(U::Call::GetTicks);
    program.byte(0x41); program.byte(0x89); program.byte(0xc4);
    sleep(program,cancel ? U::MaxSleepTicks : Delay);
    program.expect(0,114);
    program.call(U::Call::GetTicks);
    // sub eax,r12d: unsigned elapsed ticks, including counter wrap.
    program.byte(0x44); program.byte(0x29); program.byte(0xe0);
    program.byte(0x3d); program.word(Delay);
    program.byte(0x73); program.byte(14); program.exit(115);
    program.exit(0);
    if (!program.valid) return false;
    const auto baseline=Memory::PhysicalMemory::stats();
    const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
    if (!pid) return false;
    ProcessInfo info{};
    bool blocked=false;
    for (uint32_t attempt=0;attempt<64;++attempt) {
        if (!Manager::dispatch_one() || !Manager::inspect(pid,info)) break;
        if (info.state==State::Blocked && info.reason==StopReason::TimerWait) {
            blocked=true;
            break;
        }
        if (info.state==State::Exited || info.state==State::Faulted) break;
    }
    bool ok=blocked;
    const uint32_t dispatches=info.dispatches;
    const uint32_t cpu_ticks=info.cpu_ticks;
    if (ok) {
        // A separate real CPL3 task advances the hardware timer while the
        // waiter is blocked. No artificial clock injection is required.
        const uint8_t loop[]={0xeb,0xfe};
        const uint32_t clock_pid=Manager::create_test_process(loop,sizeof(loop));
        ok=clock_pid!=0;
        if (ok) {
            ok=Manager::dispatch_one() && Manager::inspect(pid,info) &&
                info.state==State::Blocked && info.dispatches==dispatches &&
                info.cpu_ticks==cpu_ticks;
        }
        if (ok && !cancel) {
            const uint32_t start=Manager::ticks();
            for (uint32_t attempt=0;ok && attempt<64 &&
                 uint32_t(Manager::ticks()-start)<Delay;++attempt) {
                ok=Manager::dispatch_one();
            }
            ok=ok && uint32_t(Manager::ticks()-start)>=Delay;
        }
        if (clock_pid) {
            const bool stopped=Manager::terminate(clock_pid,0);
            const bool reaped=Manager::reap(clock_pid);
            ok=ok && stopped && reaped;
        }
    }
    if (ok && !cancel) {
        ok=Manager::inspect(pid,info);
        if (ok && info.state!=State::Exited)
            ok=TtyProbe::dispatch_until_stop(pid,info,false);
        ok=ok && info.state==State::Exited && info.exit_code==0;
    }
    const bool stopped=Manager::terminate(pid,123);
    const bool terminal=Manager::inspect(pid,info) && info.state==State::Exited &&
        info.exit_code==(cancel ? 123u : 0u);
    const bool reaped=Manager::reap(pid);
    const auto after=Memory::PhysicalMemory::stats();
    return ok && stopped && terminal && reaped && !Manager::inspect(pid,info) &&
        after.allocated_pages==baseline.allocated_pages && after.free_pages==baseline.free_pages;
}
}

inline bool run() {
    for (uint32_t round=0;round<MaxProcesses*2;++round) {
        const bool cancel=(round%4u)!=0;
        if (!scenario(cancel)) {
            TtyProbe::text(cancel ? "[TIMER-WAIT] CANCELLATION FAILED\r\n" :
                                    "[TIMER-WAIT] DEADLINE FAILED\r\n");
            return false;
        }
        // Observe completed boot-test work without changing timer semantics.
        YuanxiangOS::BootPresentation::checkpoint();
    }
    return true;
}
}
#endif
#endif
