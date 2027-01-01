#ifndef YUANXIANGOS_PROCESS_TTY_PROBE_H
#define YUANXIANGOS_PROCESS_TTY_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER)
#include "process.h"
#include "tty.h"
#include "../../sdk/include/yuanxiangos/tty.h"
#include "../port.h"

namespace YuanxiangOS::Process::TtyProbe {
namespace {
namespace T = YuanxiangOS::Process::Tty;
namespace A = YuanxiangOS::UserABI::Tty;

// Bounded native AMD64 fixture. Every user assertion exits with a distinct
// failure code. Endpoint tokens are patched before process creation; the
// kernel verifies their actual assigned ownership before dispatch.
struct Program {
    static constexpr uint32_t Limit = 2048;
    static constexpr uint32_t Data = 2048;
    uint8_t image[4096]{};
    uint32_t cursor = 0;
    bool valid = true;
    void byte(uint8_t value) {
        if (cursor >= Limit) { valid = false; return; }
        image[cursor++] = value;
    }
    void word(uint32_t value) {
        for (uint32_t i = 0; i < 4; ++i) byte(static_cast<uint8_t>(value >> (8 * i)));
    }
    void immediate(uint8_t reg, uint32_t value) {
        byte(static_cast<uint8_t>(0xb8 + reg)); word(value);
    }
    void wide(uint8_t reg, uint64_t value) {
        byte(0x48); byte(static_cast<uint8_t>(0xb8 + reg));
        word(static_cast<uint32_t>(value)); word(static_cast<uint32_t>(value >> 32));
    }
    void address(uint8_t reg) {
        byte(0x48); byte(0x8d); byte(static_cast<uint8_t>((reg << 3) | 5));
        word(Data - (cursor + 4));
    }
    void stack(uint8_t reg) {
        byte(0x48); byte(0x8d); byte(static_cast<uint8_t>(0x84 | (reg << 3)));
        byte(0x24); word(0u - 512u);
    }
    void call(UserABI::Call number) {
        immediate(0, static_cast<uint32_t>(number)); byte(0xcd); byte(0x80);
    }
    void exit(uint32_t status) {
        immediate(3, status); call(UserABI::Call::Exit); byte(0x0f); byte(0x0b);
    }
    void expect(int32_t value, uint32_t failure) {
        byte(0x3d); word(static_cast<uint32_t>(value));
        byte(0x74); byte(14); exit(failure);
    }
    void expect_stack(uint8_t offset, uint32_t value, uint32_t failure) {
        stack(3);
        byte(0x81); byte(0x7b); byte(offset); word(value);
        byte(0x74); byte(14); exit(failure);
    }
    void arguments(uint32_t endpoint, uint32_t bytes) {
        if (endpoint) immediate(3, endpoint);
        else { byte(0x44); byte(0x89); byte(0xe3); } // mov ebx, r12d
        stack(1); immediate(2, bytes);
        immediate(6, 0); immediate(7, 0);
    }
};

inline void text(const char* value) {
    while (*value) {
        uint32_t spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 100000u) ++spin;
        if (spin == 100000u) return;
        outb(0x3f8, static_cast<uint8_t>(*value++));
    }
}

inline bool dispatch_until_stop(uint32_t pid, ProcessInfo& info, bool yield) {
    for (uint32_t attempt = 0; attempt < 64; ++attempt) {
        if (!Manager::dispatch_one() || !Manager::inspect(pid, info)) return false;
        if (info.state == State::Exited || info.state == State::Faulted) return !yield;
        if (yield && info.state == State::Ready && info.reason == StopReason::Yield) return true;
    }
    return false;
}

} // namespace

inline bool run_stream() {
    Program program{};
    // Preserve the trusted entry argument in R12D across syscall arguments.
    program.byte(0x41); program.byte(0x89); program.byte(0xfc);
    constexpr uint32_t Payload = 0x54535953; // "SYST"
    for (uint32_t i = 0; i < 4; ++i)
        program.image[Program::Data + i] = static_cast<uint8_t>(Payload >> (8 * i));

    program.arguments(0, sizeof(A::EndpointInfo));
    program.call(UserABI::Call::TtyInspect); program.expect(0, 10);
    program.expect_stack(4, A::Slave, 11);
    program.expect_stack(8, 4, 12);
    program.expect_stack(12, A::QueueCapacity, 13);
    program.expect_stack(16, 1, 14);
    program.expect_stack(20, 100, 15);
    program.expect_stack(24, 40, 16);
    program.expect_stack(32, 1, 17);

    // Failed copy into supervisor memory or read-only user image must not
    // consume any terminal input.
    program.arguments(0, 4); program.wide(1, 0x100000);
    program.call(UserABI::Call::TtyRead); program.expect(UserABI::BadAddress, 20);
    program.arguments(0, 4); program.address(1);
    program.call(UserABI::Call::TtyRead); program.expect(UserABI::BadAddress, 21);
    program.arguments(0, 4);
    program.call(UserABI::Call::TtyRead); program.expect(4, 22);
    program.expect_stack(0, 0x54534f48, 23); // "HOST"
    program.arguments(0, 4);
    program.call(UserABI::Call::TtyRead); program.expect(UserABI::WouldBlock, 24);

    program.arguments(0, 4); program.wide(1, 0x100000);
    program.call(UserABI::Call::TtyWrite); program.expect(UserABI::BadAddress, 30);
    program.arguments(0, 4); program.wide(2, 0x100000004ull);
    program.call(UserABI::Call::TtyWrite); program.expect(UserABI::InvalidArgument, 31);
    program.arguments(0, 4); program.wide(3, 0x100000001ull);
    program.call(UserABI::Call::TtyWrite); program.expect(UserABI::InvalidArgument, 32);
    program.arguments(0, 4); program.address(1);
    program.call(UserABI::Call::TtyWrite); program.expect(4, 33);

    program.arguments(0, 25); program.immediate(1, 80);
    program.call(UserABI::Call::TtyResize); program.expect(UserABI::PermissionDenied, 40);
    program.call(UserABI::Call::Yield);
    // The supervisor closes its endpoint while this process is yielded.
    program.arguments(0, 4);
    program.call(UserABI::Call::TtyRead); program.expect(0, 50);
    program.arguments(0, 4); program.address(1);
    program.call(UserABI::Call::TtyWrite); program.expect(A::PeerClosed, 51);
    program.arguments(0, 0); program.immediate(1, 0);
    program.call(UserABI::Call::TtyClose); program.expect(0, 52);
    program.call(UserABI::Call::TtyClose); program.expect(A::InvalidHandle, 53);
    program.exit(0);
    if (!program.valid) return false;

    const auto baseline = T::statistics();
    const uint32_t pid = Manager::create_test_process(program.image, sizeof(program.image));
    if (!pid) return false;
    T::Endpoint master = 0, slave = 0;
    uint32_t count = 0;
    bool ok = T::create(T::KernelOwner, pid, master, slave) == T::Result::Ok;
    if (ok) ok = !Manager::configure_tty_endpoint(pid, master) &&
        Manager::configure_tty_endpoint(pid, slave) &&
        T::resize(T::KernelOwner, master, {100, 40}) == T::Result::Ok &&
        T::write(T::KernelOwner, master, "HOST", 4, count) == T::Result::Ok && count == 4;
    ProcessInfo info{};
    if (ok) ok = dispatch_until_stop(pid, info, true);
    if (ok) {
        uint32_t received = 0;
        ok = !Manager::configure_tty_endpoint(pid, slave) &&
            T::read(T::KernelOwner, master, &received, sizeof(received), count) == T::Result::Ok &&
            count == 4 && received == Payload &&
            T::read(T::KernelOwner, master, &received, sizeof(received), count) == T::Result::WouldBlock;
    }
    if (master) {
        const bool closed = T::close(T::KernelOwner, master) == T::Result::Ok;
        ok = ok && closed;
    }
    if (ok) ok = dispatch_until_stop(pid, info, false) && info.state == State::Exited && info.exit_code == 0;
    const bool terminated = Manager::terminate(pid, 255);
    const bool reaped = Manager::reap(pid);
    const auto after = T::statistics();
    ok = ok && terminated && reaped && after.active_sessions == baseline.active_sessions &&
        after.active_endpoints == baseline.active_endpoints && after.buffered_bytes == baseline.buffered_bytes;
    text(ok ? "[TTY] RING3 STREAM AND COPY SAFETY PASS\r\n" : "[TTY] RING3 STREAM FAILED\r\n");
    return ok;
}

inline bool run_lifecycle(uint32_t scenario) {
    Program program{};
    program.byte(0x41); program.byte(0x89); program.byte(0xfc);
    program.arguments(0, 4); program.address(1);
    program.call(UserABI::Call::TtyWrite); program.expect(4, 60);
    program.call(UserABI::Call::Yield);
    if (scenario == 1) {
        program.byte(0x0f); program.byte(0x0b); // Actual CPL3 UD2 fault.
    } else {
        program.exit(0);
    }
    constexpr uint32_t Payload = 0x454e4f44; // "DONE"
    for (uint32_t i = 0; i < 4; ++i)
        program.image[Program::Data + i] = static_cast<uint8_t>(Payload >> (8 * i));
    if (!program.valid) return false;
    const auto baseline = T::statistics();
    const uint32_t pid = Manager::create_test_process(program.image, sizeof(program.image));
    if (!pid) return false;
    T::Endpoint master = 0, slave = 0;
    bool ok = T::create(T::KernelOwner, pid, master, slave) == T::Result::Ok;
    if (ok) ok = Manager::configure_tty_endpoint(pid, slave);
    ProcessInfo info{};
    if (ok) ok = dispatch_until_stop(pid, info, true);
    T::EndpointInfo endpoint{};
    if (ok) ok = T::inspect(T::KernelOwner, master, endpoint) == T::Result::Ok &&
        endpoint.peer_open && endpoint.readable_bytes == 4 && T::owner_endpoint_count(pid) == 1;
    if (ok) {
        if (scenario == 2) {
            ok = Manager::terminate(pid, 123) && Manager::inspect(pid, info) &&
                info.state == State::Exited && info.exit_code == 123;
        } else {
            ok = dispatch_until_stop(pid, info, false);
            if (ok) ok = scenario == 1 ?
                info.state == State::Faulted && info.fault_vector == 6 :
                info.state == State::Exited && info.exit_code == 0;
        }
    }
    // Closure must already be observable before process reap.
    if (ok) {
        uint32_t count = 0, received = 0;
        ok = T::owner_endpoint_count(pid) == 0 &&
            T::inspect(pid, slave, endpoint) == T::Result::InvalidEndpoint &&
            T::inspect(T::KernelOwner, master, endpoint) == T::Result::Ok &&
            !endpoint.peer_open && endpoint.readable_bytes == 4 && !endpoint.writable_bytes &&
            T::read(T::KernelOwner, master, &received, 4, count) == T::Result::Ok &&
            count == 4 && received == Payload &&
            T::read(T::KernelOwner, master, &received, 4, count) == T::Result::Ok && count == 0 &&
            T::write(T::KernelOwner, master, &received, 4, count) == T::Result::PeerClosed;
    }
    const bool terminated = Manager::terminate(pid, 255);
    const bool reaped = Manager::reap(pid);
    const bool closed = !master || T::close(T::KernelOwner, master) == T::Result::Ok;
    const auto after = T::statistics();
    ok = ok && terminated && reaped && closed && !Manager::inspect(pid, info) &&
        after.active_sessions == baseline.active_sessions &&
        after.active_endpoints == baseline.active_endpoints && after.buffered_bytes == baseline.buffered_bytes;
    if (ok) text(scenario == 0 ? "[TTY] EXIT CLEANUP PASS\r\n" :
                 scenario == 1 ? "[TTY] FAULT CLEANUP PASS\r\n" : "[TTY] TERMINATION CLEANUP PASS\r\n");
    else text("[TTY] LIFECYCLE FAILED\r\n");
    return ok;
}

inline bool run_foreign_access() {
    const auto baseline = T::statistics();
    T::Endpoint master = 0, slave = 0;
    if (T::create(T::KernelOwner, T::KernelOwner, master, slave) != T::Result::Ok) return false;
    Program program{};
    constexpr UserABI::Call calls[] = {UserABI::Call::TtyRead, UserABI::Call::TtyWrite,
        UserABI::Call::TtyInspect, UserABI::Call::TtyResize, UserABI::Call::TtyClose};
    for (auto call : calls) {
        program.arguments(master, 4);
        program.call(call); program.expect(UserABI::PermissionDenied, 70);
    }
    program.exit(0);
    uint32_t count = 0;
    bool ok = program.valid && T::write(T::KernelOwner, slave, "SAFE", 4, count) == T::Result::Ok && count == 4;
    const uint32_t pid = ok ? Manager::create_test_process(program.image, sizeof(program.image)) : 0;
    ProcessInfo info{};
    ok = ok && pid && !Manager::configure_tty_endpoint(pid, master) &&
        dispatch_until_stop(pid, info, false) && info.state == State::Exited && info.exit_code == 0;
    if (pid) {
        const bool terminated = Manager::terminate(pid, 255);
        const bool reaped = Manager::reap(pid);
        ok = ok && terminated && reaped;
    }
    T::EndpointInfo endpoint{};
    uint32_t received = 0;
    ok = ok && T::inspect(T::KernelOwner, master, endpoint) == T::Result::Ok &&
        endpoint.peer_open && endpoint.readable_bytes == 4 && endpoint.resize_sequence == 0 &&
        T::read(T::KernelOwner, master, &received, 4, count) == T::Result::Ok &&
        count == 4 && received == 0x45464153u;
    const bool close_master = T::close(T::KernelOwner, master) == T::Result::Ok;
    const bool close_slave = T::close(T::KernelOwner, slave) == T::Result::Ok;
    const auto after = T::statistics();
    ok = ok && close_master && close_slave && after.active_sessions == baseline.active_sessions &&
        after.active_endpoints == baseline.active_endpoints && after.buffered_bytes == baseline.buffered_bytes;
    text(ok ? "[TTY] RING3 FOREIGN ENDPOINT REJECTED PASS\r\n" : "[TTY] OWNERSHIP FAILED\r\n");
    return ok;
}

inline bool run_wait() {
    Program program{};
    program.byte(0x41); program.byte(0x89); program.byte(0xfc);
    // Timeout zero must not block an empty, live endpoint.
    program.arguments(0, 0); program.immediate(1, A::Readable);
    program.call(UserABI::Call::TtyWait); program.expect(UserABI::WouldBlock, 80);
    // The supervisor has already filled the outgoing queue.
    program.arguments(0, 0); program.immediate(1, A::Writable);
    program.call(UserABI::Call::TtyWait); program.expect(UserABI::WouldBlock, 81);
    program.arguments(0, 0); program.immediate(1, 8);
    program.call(UserABI::Call::TtyWait); program.expect(UserABI::InvalidArgument, 82);
    program.arguments(0, A::MaxWaitTicks + 1); program.immediate(1, A::Readable);
    program.call(UserABI::Call::TtyWait); program.expect(UserABI::InvalidArgument, 83);
    program.arguments(0, 1000); program.immediate(1, A::Readable);
    program.call(UserABI::Call::TtyWait); program.expect(A::Readable, 84);
    program.arguments(0, 4);
    program.call(UserABI::Call::TtyRead); program.expect(4, 85);
    program.expect_stack(0, 0x454b4157u, 86); // WAKE
    // The supervisor prefilled the entire outgoing queue. A read on the
    // master side must wake the blocked slave writer.
    program.arguments(0, 1000); program.immediate(1, A::Writable);
    program.call(UserABI::Call::TtyWait); program.expect(A::Writable, 87);
    program.arguments(0, 2); program.immediate(1, A::Readable);
    program.call(UserABI::Call::TtyWait); program.expect(A::TimedOut, 88);
    program.arguments(0, 1000); program.immediate(1, A::Readable);
    program.call(UserABI::Call::TtyWait); program.expect(A::Readable | A::Hangup, 89);
    program.arguments(0, 4);
    program.call(UserABI::Call::TtyRead); program.expect(0, 90);
    program.exit(0);
    if (!program.valid) return false;
    const auto baseline = T::statistics();
    const uint32_t pid = Manager::create_test_process(program.image, sizeof(program.image));
    if (!pid) return false;
    T::Endpoint master = 0, slave = 0;
    bool ok = T::create(T::KernelOwner, pid, master, slave) == T::Result::Ok;
    if (ok) ok = Manager::configure_tty_endpoint(pid, slave);
    uint8_t data[T::TransferCapacity]{};
    uint32_t count = 0;
    for (uint32_t n = 0; ok && n < T::QueueCapacity; n += sizeof(data))
        ok = T::write(pid, slave, data, sizeof(data), count) == T::Result::Ok && count == sizeof(data);
    ProcessInfo info{};
    for (uint32_t stage = 0; ok && stage < 4; ++stage) {
        bool blocked = false;
        for (uint32_t attempt = 0; attempt < 64; ++attempt) {
            if (!Manager::dispatch_one() || !Manager::inspect(pid, info)) break;
            if (info.state == State::Blocked && info.reason == StopReason::TtyWait) { blocked = true; break; }
            if (info.state == State::Exited || info.state == State::Faulted) break;
        }
        ok = blocked;
        if (!ok) {
            text("[TTY] WAIT BLOCK STATE FAILED\r\n");
            break;
        }
        text(stage == 0 ? "[TTY] WAIT READ BLOCKED\r\n" :
             stage == 1 ? "[TTY] WAIT WRITE BLOCKED\r\n" :
             stage == 2 ? "[TTY] WAIT TIMEOUT BLOCKED\r\n" :
                          "[TTY] WAIT HANGUP BLOCKED\r\n");
        if (stage == 0) {
            // No event is pending: dispatch must not run this process.
            const uint32_t dispatches = info.dispatches;
            Manager::dispatch_one();
            ok = Manager::inspect(pid, info) && info.state == State::Blocked && info.dispatches == dispatches &&
                T::write(T::KernelOwner, master, "WAKE", 4, count) == T::Result::Ok && count == 4;
        } else if (stage == 1) {
            ok = T::read(T::KernelOwner, master, data, sizeof(data), count) == T::Result::Ok && count == sizeof(data);
        } else if (stage == 2) {
            // Boot probes may execute with supervisor interrupts disabled.
            // Run a separate CPL3 CPU fixture to advance the real timer through
            // the existing preemption path, without changing interrupt policy.
            const uint8_t loop[] = {0xeb, 0xfe};
            const uint32_t clock_pid = Manager::create_test_process(loop, sizeof(loop));
            const uint32_t start = Manager::ticks();
            ok = clock_pid != 0;
            for (uint32_t attempt = 0; ok && attempt < 8 &&
                 static_cast<uint32_t>(Manager::ticks() - start) < 3; ++attempt)
                ok = Manager::dispatch_one();
            if (clock_pid) {
                const bool stopped = Manager::terminate(clock_pid, 0);
                const bool reclaimed = Manager::reap(clock_pid);
                ok = ok && stopped && reclaimed;
            }
            ok = ok && static_cast<uint32_t>(Manager::ticks() - start) >= 3;
        } else {
            ok = T::close(T::KernelOwner, master) == T::Result::Ok;
            if (ok) master = 0;
        }
    }
    if (ok) ok = dispatch_until_stop(pid, info, false) && info.state == State::Exited && info.exit_code == 0;
    const bool terminated = Manager::terminate(pid, 255);
    const bool reaped = Manager::reap(pid);
    const bool closed = !master || T::close(T::KernelOwner, master) == T::Result::Ok;
    const auto after = T::statistics();
    ok = ok && terminated && reaped && closed && after.active_sessions == baseline.active_sessions &&
        after.active_endpoints == baseline.active_endpoints && after.buffered_bytes == baseline.buffered_bytes;
    text(ok ? "[TTY] BLOCKING READINESS AND TIMEOUT PASS\r\n" : "[TTY] WAIT FAILED\r\n");
    return ok;
}

inline bool run_wait_reclamation() {
    Program program{};
    program.byte(0x41); program.byte(0x89); program.byte(0xfc);
    program.arguments(0, A::MaxWaitTicks); program.immediate(1, A::Readable);
    program.call(UserABI::Call::TtyWait); program.expect(A::Readable, 91);
    program.exit(0);
    if (!program.valid) return false;
    const auto baseline=T::statistics();
    uint32_t previous_pid=0;
    T::Endpoint previous_slave=0;
    bool ok=true;
    // More rounds than task capacity: leaked wait records or task slots
    // must eventually prevent creation or blocking of a replacement.
    for (uint32_t round=0;ok && round<MaxProcesses*2;++round) {
        const uint32_t pid=Manager::create_test_process(program.image,sizeof(program.image));
        if (!pid) { ok=false; break; }
        T::Endpoint master=0,slave=0;
        ok=pid>previous_pid && T::create(T::KernelOwner,pid,master,slave)==T::Result::Ok;
        if (ok) ok=slave>previous_slave && Manager::configure_tty_endpoint(pid,slave);
        ProcessInfo info{};
        bool blocked=false;
        for (uint32_t attempt=0;ok && attempt<64;++attempt) {
            if (!Manager::dispatch_one() || !Manager::inspect(pid,info)) break;
            if (info.state==State::Blocked && info.reason==StopReason::TtyWait) { blocked=true; break; }
            if (info.state==State::Exited || info.state==State::Faulted) break;
        }
        ok=ok && blocked;
        uint32_t count=0;
        if (ok && previous_slave) {
            const uint32_t dispatches=info.dispatches;
            ok=T::write(previous_pid,previous_slave,"X",1,count)==T::Result::InvalidEndpoint && !count;
            Manager::dispatch_one();
            ok=ok && Manager::inspect(pid,info) && info.state==State::Blocked && info.dispatches==dispatches;
        }
        // Queue an actual readiness hint before cancellation. Do not
        // let the scheduler consume it until terminal cleanup is done.
        if (ok) ok=T::write(T::KernelOwner,master,"X",1,count)==T::Result::Ok && count==1;
        if (ok && (round&1u)) {
            ok=dispatch_until_stop(pid,info,false) && info.state==State::Exited && info.exit_code==0;
        }
        const bool terminated=Manager::terminate(pid,123);
        const bool terminal=Manager::inspect(pid,info) && info.state==State::Exited;
        const bool status_ok=terminal && info.exit_code==((round&1u)?0u:123u);
        const bool reaped=Manager::reap(pid);
        const bool absent=!Manager::inspect(pid,info);
        const bool closed=!master || T::close(T::KernelOwner,master)==T::Result::Ok;
        const auto after=T::statistics();
        ok=ok && terminated && status_ok && reaped && absent && closed &&
            T::owner_endpoint_count(pid)==0 && after.active_sessions==baseline.active_sessions &&
            after.active_endpoints==baseline.active_endpoints && after.buffered_bytes==baseline.buffered_bytes;
        previous_pid=pid;
        previous_slave=slave;
    }
    text(ok ? "[TTY] BLOCKED TERMINATION AND WAIT GENERATION REUSE PASS\r\n" :
              "[TTY] WAIT RECLAMATION FAILED\r\n");
    return ok;
}

inline bool run() {
    const bool waiting = run_wait();
    const bool wait_reclamation = run_wait_reclamation();
    const bool streams = run_stream();
    const bool ownership = run_foreign_access();
    const bool normal_exit = run_lifecycle(0);
    const bool fault = run_lifecycle(1);
    const bool terminated = run_lifecycle(2);
    return waiting && wait_reclamation && streams && ownership && normal_exit && fault && terminated;
}

} // namespace YuanxiangOS::Process::TtyProbe
#endif
#endif
