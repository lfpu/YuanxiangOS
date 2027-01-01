#ifndef YUANXIANGOS_PROCESS_STORAGE_WAIT_PROBE_H
#define YUANXIANGOS_PROCESS_STORAGE_WAIT_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
#include "tty_probe.h"
#include "../storage/virtio_blk.h"
#include "../memory/physical_memory.h"
#include "../platform/clock.h"

namespace YuanxiangOS::Process::StorageWaitProbe {
namespace {
namespace B = YuanxiangOS::Storage::VirtioBlk;
namespace S = YuanxiangOS::Storage;
namespace U = YuanxiangOS::UserABI;
using TtyProbe::Program;
constexpr auto ReadCall = static_cast<U::Call>(0x7fff0001u);

inline void request(Program& program, bool invalid_address = false, uint32_t bytes = S::SectorBytes) {
    if (invalid_address) program.wide(3,0x100000u);
    else program.stack(3);
    program.immediate(1,bytes);
    program.immediate(2,0);
    program.immediate(6,0);
    program.immediate(7,0);
    program.call(ReadCall);
}

inline uint32_t expected_word(uint64_t lba) {
    uint32_t result=0;
    for (uint32_t i=0;i<4;++i) {
        const uint8_t byte=static_cast<uint8_t>(lba*17u+(lba>>8u)*13u+i*29u+0x5au);
        result|=uint32_t(byte)<<(8u*i);
    }
    return result;
}

inline bool unauthorized() {
    Program program;
    request(program);
    program.expect(U::PermissionDenied,130);
    program.exit(0);
    if (!program.valid) return false;
    const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
    if (!pid) return false;
    ProcessInfo info{};
    const bool ok=TtyProbe::dispatch_until_stop(pid,info,false) &&
        info.state==State::Exited && info.exit_code==0;
    const bool stopped=Manager::terminate(pid,255);
    const bool reclaimed=Manager::reap(pid);
    return ok && stopped && reclaimed;
}

inline bool scenario(S::DeviceId device,S::MediaGeneration media,uint32_t round) {
    const uint64_t lba=(uint64_t(round)*97u)%8192u;
    const bool cancel=(round%4u)==1u;
    const bool bad_address=(round%4u)==2u;
    const bool cancel_completed=(round%4u)==3u;
    Program program;
    request(program,false,511);
    program.expect(U::InvalidArgument,131);
    request(program,bad_address);
    program.expect(bad_address ? U::BadAddress : 512,132);
    if (!bad_address) program.expect_stack(0,expected_word(lba),133);
    program.exit(0);
    if (!program.valid) return false;
    const auto baseline=Memory::PhysicalMemory::stats();
    const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
    if (!pid) return false;
    bool ok=Manager::configure_storage_probe(pid,device,media,lba);
    if (ok) ok=!Manager::configure_storage_probe(pid,device,media,lba);
    ProcessInfo info{};
    bool blocked=false;
    for (uint32_t attempt=0;ok && attempt<64;++attempt) {
        if (!Manager::dispatch_one() || !Manager::inspect(pid,info)) break;
        if (info.state==State::Blocked && info.reason==StopReason::StorageWait) {
            blocked=true;
            break;
        }
        if (info.state==State::Exited || info.state==State::Faulted) break;
    }
    ok=ok && blocked;
    const uint32_t dispatches=info.dispatches;
    if (ok) {
        // Hardware may have completed, but no main-context completion
        // publication has occurred. Do not dispatch the waiter prematurely.
        Manager::dispatch_one();
        ok=Manager::inspect(pid,info) && info.state==State::Blocked &&
            info.dispatches==dispatches;
    }
    bool terminated=false;
    B::ReadTicket competing{};
    if (ok && cancel) {
        terminated=Manager::terminate(pid,123);
        ok=terminated && B::submit_read(device,media,lba,1,competing)==S::Result::Busy;
    }
    if (ok) {
        // A separate real CPL3 process provides forward progress without
        // re-entering the blocked process or retaining its execution lease.
        const uint8_t code[]={0xeb,0xfe};
        const uint32_t worker=Manager::create_test_process(code,sizeof(code));
        ok=worker!=0;
        if (ok) ok=Manager::dispatch_one();
        if (worker) {
            const bool stopped=Manager::terminate(worker,0);
            const bool reclaimed=Manager::reap(worker);
            ok=ok && stopped && reclaimed;
        }
    }
    if (ok && cancel_completed) {
        // Publish the hardware result without consuming the scheduler hint.
        // terminate() must cancel either Submitted or Completed ownership.
        for (uint32_t attempt=0;attempt<1024;++attempt) B::service_read_completion();
        terminated=Manager::terminate(pid,123);
        ok=terminated;
    }
    if (ok && !cancel && !cancel_completed) {
        bool exited=false;
        for (uint32_t attempt=0;attempt<1000000u;++attempt) {
            B::service_read_completion();
            Manager::dispatch_one();
            if (!Manager::inspect(pid,info)) break;
            if (info.state==State::Exited) { exited=info.exit_code==0; break; }
            if (info.state==State::Faulted) break;
        }
        ok=exited;
    }
    const bool stopped=Manager::terminate(pid,123);
    const bool terminal=Manager::inspect(pid,info) && info.state==State::Exited &&
        info.exit_code==((cancel || cancel_completed) ? 123u : 0u);
    const bool reclaimed=Manager::reap(pid);
    // Published cancellation does not release DMA. Drain the independent
    // backend request only after the process address space is reclaimed.
    uint8_t sector[S::SectorBytes]{};
    S::Result drained=S::Result::Busy;
    for (uint32_t attempt=0;attempt<1000000u && drained==S::Result::Busy;++attempt) {
        B::service_read_completion();
        drained=S::BlockDevice::read(device,lba,1,sector,sizeof(sector));
    }
    const auto after=Memory::PhysicalMemory::stats();
    return ok && stopped && terminal && reclaimed && !Manager::inspect(pid,info) &&
        drained==S::Result::Ok && after.allocated_pages==baseline.allocated_pages &&
        after.free_pages==baseline.free_pages;
}
}

inline bool fault(S::DeviceId device,S::MediaGeneration media,bool quarantine) {
    Program program;
    request(program);
    program.expect(quarantine ? -19 : -110,134);
    program.exit(0);
    if (!program.valid) return false;
    const auto baseline=Memory::PhysicalMemory::stats();
    const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
    if (!pid) return false;
    bool ok=Manager::configure_storage_probe(pid,device,media,0);
    if (ok) ok=B::fixture_withhold_read_completion(quarantine);
    ProcessInfo info{};
    bool blocked=false;
    for (uint32_t attempt=0;ok && attempt<64;++attempt) {
        if (!Manager::dispatch_one() || !Manager::inspect(pid,info)) break;
        if (info.state==State::Blocked && info.reason==StopReason::StorageWait) {
            blocked=true;
            break;
        }
        if (info.state==State::Exited || info.state==State::Faulted) break;
    }
    ok=ok && blocked;
    const uint32_t start=Platform::Clock::ticks();
    const uint8_t loop[]={0xeb,0xfe};
    const uint32_t worker=ok ? Manager::create_test_process(loop,sizeof(loop)) : 0;
    ok=ok && worker!=0;
    bool exited=false;
    for (uint32_t attempt=0;ok && attempt<2048;++attempt) {
        B::service_read_completion();
        Manager::dispatch_one();
        if (!Manager::inspect(pid,info)) break;
        if (info.state==State::Exited) {
            exited=info.exit_code==0;
            break;
        }
        if (info.state==State::Faulted || uint32_t(Platform::Clock::ticks()-start)>500u) break;
    }
    const uint32_t elapsed=uint32_t(Platform::Clock::ticks()-start);
    ok=ok && exited && elapsed>=90u;
    if (worker) {
        const bool stopped=Manager::terminate(worker,0);
        const bool reclaimed=Manager::reap(worker);
        ok=ok && stopped && reclaimed;
    }
    const bool stopped=Manager::terminate(pid,255);
    const bool reclaimed=Manager::reap(pid);
    ok=ok && stopped && reclaimed && !Manager::inspect(pid,info);
    B::service_presence();
    S::DeviceInfo device_info{};
    ok=ok && !B::ready() && B::device_id()==device &&
        S::BlockDevice::inspect(device,device_info) && !device_info.online &&
        !S::BlockDevice::media_current(device,media);
    const auto after=Memory::PhysicalMemory::stats();
    if (quarantine) {
        ok=ok && after.allocated_pages==baseline.allocated_pages &&
            after.free_pages==baseline.free_pages;
        for (uint32_t attempt=0;attempt<3;++attempt) {
            ok=ok && !B::initialize() && !B::stop();
            B::service_read_completion();
        }
    } else {
        ok=ok && after.allocated_pages<baseline.allocated_pages &&
            after.free_pages>baseline.free_pages;
    }
    if (ok) TtyProbe::text(quarantine ?
        "[STORAGE-WAIT-FAULT] RING3 DEVICE FAILURE AND DMA RETAINED PASS\r\n" :
        "[STORAGE-WAIT-FAULT] RING3 TIMEOUT AND DMA RELEASED PASS\r\n");
    return ok;
}

inline bool run(S::DeviceId device,S::MediaGeneration media) {
    if (!unauthorized()) {
        TtyProbe::text("[STORAGE-WAIT] UNAUTHORIZED ACCESS FAILED\r\n");
        return false;
    }
    TtyProbe::text("[STORAGE-WAIT] UNAUTHORIZED RAW ACCESS REJECTED PASS\r\n");
    for (uint32_t round=0;round<MaxProcesses*2;++round) {
        if (!scenario(device,media,round)) {
            TtyProbe::text("[STORAGE-WAIT] RING3 LIFECYCLE FAILED\r\n");
            return false;
        }
    }
    TtyProbe::text("[STORAGE-WAIT] 32 RING3 BLOCK WAKE COPY CANCEL RECLAIM PASS\r\n");
    return true;
}
}
#endif
#endif
