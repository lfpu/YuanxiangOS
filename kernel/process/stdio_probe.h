#ifndef YUANXIANGOS_PROCESS_STDIO_PROBE_H
#define YUANXIANGOS_PROCESS_STDIO_PROBE_H

#include "execution_manager.h"
#include "startup_context.h"
#include "standard_streams.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Process::StdioProbe {

inline bool expect(Tty::Endpoint endpoint, const char* expected, uint32_t bytes) {
    char buffer[32]{};
    uint32_t transferred = 0;
    if (bytes > sizeof(buffer) || Tty::read(0, endpoint, buffer, bytes, transferred) != Tty::Result::Ok || transferred != bytes) return false;
    for (uint32_t i = 0; i < bytes; ++i)
        if (buffer[i] != expected[i]) return false;
    return true;
}

inline bool blocked(uint32_t pid) {
    ProcessInfo info{};
    if (!Manager::inspect(pid, info)) return false;
    const uint32_t previous_dispatches = info.dispatches;
    for (uint32_t i = 0; i < 128; ++i) {
        if (!Manager::inspect(pid, info)) return false;
        if (info.state == State::Blocked && info.dispatches > previous_dispatches)
            return info.reason == StopReason::TtyWait;
        if (info.state == State::Exited || info.state == State::Faulted) return false;
        if (!Manager::dispatch_one()) return false;
    }
    return false;
}

inline bool lifecycle(char scenario) {
    const auto memory_before = Memory::PhysicalMemory::stats();
    const auto tty_before = Tty::statistics();
    const auto active_before = ExecutionManager::active_count();
    const char mode[] = {scenario, 0};
    const char* argv[] = {"stdio-probe", mode};
    StartupRequest request{301, UserABI::CliMode, 2, argv, 0, nullptr, "/", 0, 0, 0, 0};
    ExecutionManager::StandardPeers peers{};
    uint32_t pid = 0;
    if (ExecutionManager::prepare_with_streams(request, 0, peers, pid) != Result::Ok || !pid) return false;
    bool ok = ExecutionManager::commit(pid);
    ProcessInfo info{};
    if (ok && scenario == 'F') {
        for (uint32_t i = 0; i < 64; ++i) {
            if (!Manager::dispatch_one() || !Manager::inspect(pid, info)) { ok = false; break; }
            if (info.state == State::Faulted || info.state == State::Exited) break;
        }
        ok = ok && info.state == State::Faulted && info.fault_vector == 6;
    } else if (ok) {
        ok = blocked(pid) && expect(peers.error, "LIVE", 4);
        if (ok && scenario == 'K') {
            ok = Manager::terminate(pid, 76) && Manager::inspect(pid, info) &&
                 info.state == State::Exited && info.exit_code == 76;
        } else if (ok && scenario == 'T') {
            const uint8_t loop[] = {0xeb, 0xfe};
            const uint32_t clock_pid = Manager::create_test_process(loop, sizeof(loop));
            const uint32_t start = Manager::ticks();
            ok = clock_pid != 0;
            for (uint32_t i = 0; ok && i < 8 && uint32_t(Manager::ticks() - start) < 4; ++i)
                ok = Manager::dispatch_one();
            if (clock_pid) {
                const bool stopped = Manager::terminate(clock_pid, 0);
                const bool reclaimed = Manager::reap(clock_pid);
                ok = ok && stopped && reclaimed;
            }
            ok = ok && uint32_t(Manager::ticks() - start) >= 4;
            for (uint32_t i = 0; ok && i < 64; ++i) {
                if (!Manager::inspect(pid, info)) { ok = false; break; }
                if (info.state == State::Exited || info.state == State::Faulted) break;
                ok = Manager::dispatch_one();
            }
            ok = ok && Manager::inspect(pid, info) && info.state == State::Exited &&
                 info.exit_code == 75 && expect(peers.output, "TIMEOUT", 7);
        } else ok = false;
    }
    if (ok && scenario == 'F') ok = expect(peers.error, "LIVE", 4);
    if (ok) {
        ok = !Tty::owner_endpoint_count(pid);
        const Tty::Endpoint endpoints[] = {peers.input, peers.output, peers.error};
        for (auto endpoint : endpoints) {
            Tty::EndpointInfo endpoint_info{};
            if (Tty::inspect(0, endpoint, endpoint_info) != Tty::Result::Ok || endpoint_info.peer_open) ok = false;
        }
    }
    if (ok) ok = ExecutionManager::reap(pid);
    if (!ok) ExecutionManager::cancel(pid, 0xffffffffu);
    const Tty::Endpoint masters[] = {peers.input, peers.output, peers.error};
    for (auto master : masters)
        if (Tty::close(0, master) != Tty::Result::Ok) ok = false;
    const auto after = Tty::statistics();
    const auto memory_after = Memory::PhysicalMemory::stats();
    return ok && !Manager::inspect(pid, info) && ExecutionManager::active_count() == active_before &&
           after.active_sessions == tty_before.active_sessions &&
           after.active_endpoints == tty_before.active_endpoints &&
           after.buffered_bytes == tty_before.buffered_bytes &&
           memory_after.free_pages == memory_before.free_pages &&
           memory_after.allocated_pages == memory_before.allocated_pages &&
           memory_after.reserved_pages == memory_before.reserved_pages;
}

inline bool run() {
    const auto memory_before = Memory::PhysicalMemory::stats();
    const auto tty_before = Tty::statistics();
    const auto active_before = ExecutionManager::active_count();
    const char* argv[] = {"stdio-probe"};
    StartupRequest request{301, UserABI::CliMode, 1, argv, 0, nullptr, "/", 0, 0, 0, 0};
    ExecutionManager::StandardPeers peers{};
    uint32_t pid = 0;
    if (ExecutionManager::prepare_with_streams(request, 0, peers, pid) != Result::Ok || !pid) return false;
    bool ok = ExecutionManager::commit(pid);
    if (ok) ok = blocked(pid) && expect(peers.output, "READY", 5);
    uint32_t transferred = 0;
    if (ok) ok = Tty::write(0, peers.input, "abc", 3, transferred) == Tty::Result::Ok && transferred == 3;
    if (ok) ok = blocked(pid) && expect(peers.error, "FULL", 4);
    if (ok) ok = expect(peers.output, "QQQ", 3);
    if (ok) ok = blocked(pid) && expect(peers.error, "PARTIAL", 7);
    if (ok) {
        char buffer[Tty::TransferCapacity]{};
        uint32_t total = 0;
        for (uint32_t i = 0; i < 8; ++i) {
            transferred = 0;
            if (Tty::read(0, peers.output, buffer, sizeof(buffer), transferred) != Tty::Result::Ok) { ok = false; break; }
            if (!transferred) break;
            total += transferred;
            for (uint32_t j = 0; j < transferred; ++j) if (buffer[j] != 'Q') ok = false;
        }
        ok = ok && total == Tty::QueueCapacity;
    }
    if (ok) {
        ok = Tty::close(0, peers.input) == Tty::Result::Ok;
        if (ok) peers.input = 0;
    }
    ProcessInfo info{};
    if (ok) {
        for (uint32_t i = 0; i < 128; ++i) {
            if (!Manager::inspect(pid, info)) { ok = false; break; }
            if (info.state == State::Exited || info.state == State::Faulted) break;
            if (!Manager::dispatch_one()) { ok = false; break; }
        }
        ok = ok && Manager::inspect(pid, info) && info.state == State::Exited &&
             info.exit_code == 74 && info.dispatches >= 4 && expect(peers.error, "EOF", 3);
        if (ok) ok = !Tty::owner_endpoint_count(pid) && ExecutionManager::reap(pid);
    }
    if (!ok) ExecutionManager::cancel(pid, 0xffffffffu);
    const Tty::Endpoint remaining[] = {peers.input, peers.output, peers.error};
    for (auto endpoint : remaining)
        if (endpoint && Tty::close(0, endpoint) != Tty::Result::Ok) ok = false;
    const auto after = Tty::statistics();
    const auto memory_after = Memory::PhysicalMemory::stats();
    return ok && !Manager::inspect(pid, info) && ExecutionManager::active_count() == active_before &&
           after.active_sessions == tty_before.active_sessions &&
           after.active_endpoints == tty_before.active_endpoints &&
           after.buffered_bytes == tty_before.buffered_bytes &&
           memory_after.free_pages == memory_before.free_pages &&
           memory_after.allocated_pages == memory_before.allocated_pages &&
           memory_after.reserved_pages == memory_before.reserved_pages;
}

}
#endif
