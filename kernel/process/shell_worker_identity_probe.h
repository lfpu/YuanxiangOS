#ifndef YUANXIANGOS_SHELL_WORKER_IDENTITY_PROBE_H
#define YUANXIANGOS_SHELL_WORKER_IDENTITY_PROBE_H

#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER)
#include "shell_worker.h"
#include "process.h"
#include "tty.h"
#include "../../sdk/include/yuanxiangos/syscall.h"
#include "../fs.h"
#include "../loader/user_elf_loader.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS::Process::ShellWorkerIdentityProbe {

inline bool run() {
    FS::Handle file{};
    if (!FS::open("/Applications/ShellWorker.xap", &file) ||
        !file.entry || !file.entry->data || file.entry->size < 64) return false;
    const auto* source = file.entry->data;
    const uint32_t bytes = file.entry->size;
    // An untrusted boot module must never execute. Test the actual launch
    // path before allocating a copy or modifying any executable bytes.
    if (!ShellWorker::verify_image(source, bytes)) {
        constexpr uint8_t code[] = {0x0f, 0x0b};
        const auto baseline = Memory::PhysicalMemory::stats();
        const auto workers = ShellWorker::statistics();
        const auto terminals = Tty::statistics();
        const uint32_t owner = Manager::create_test_process(code, sizeof(code));
        if (!owner) return false;
        const int32_t result = ShellWorker::start(owner);
        const bool rejected = result == UserABI::PermissionDenied;
        const bool stopped = Manager::terminate(owner, 0);
        const bool reaped = Manager::reap(owner);
        ShellWorker::poll();
        const auto after = Memory::PhysicalMemory::stats();
        const auto workers_after = ShellWorker::statistics();
        const auto terminals_after = Tty::statistics();
        const bool ok = rejected && stopped && reaped &&
            workers_after.active == workers.active && workers_after.started == workers.started &&
            terminals_after.active_sessions == terminals.active_sessions &&
            terminals_after.active_endpoints == terminals.active_endpoints &&
            after.allocated_pages == baseline.allocated_pages && after.free_pages == baseline.free_pages;
        return ok;
    }
    if (ShellWorker::verify_image(nullptr, bytes) ||
        ShellWorker::verify_image(source, bytes - 1)) return false;
    constexpr uint32_t PageBytes = 4096;
    const uint32_t pages = (bytes + PageBytes - 1) / PageBytes;
    const auto before = Memory::PhysicalMemory::stats();
    const uintptr_t physical = Memory::PhysicalMemory::allocate(pages);
    if (!physical) return false;
    auto* copy = reinterpret_cast<uint8_t*>(physical);
    for (uint32_t i = 0; i < bytes; ++i) copy[i] = source[i];
    bool ok = ShellWorker::verify_image(copy, bytes);
    copy[9] ^= 1; // Reserved ELF identification byte; executable unchanged.
    Loader::UserLoadPlan plan{};
    ok = ok && Loader::UserElfLoader::validate(copy, bytes, plan) &&
        !ShellWorker::verify_image(copy, bytes);
    copy[9] ^= 1;
    ok = ok && ShellWorker::verify_image(copy, bytes) &&
        ShellWorker::verify_image(source, bytes);
    for (uint32_t i = 0; i < pages * PageBytes; ++i) copy[i] = 0;
    const bool released = Memory::PhysicalMemory::release(physical, pages);
    ok = ok && released;
    const auto after = Memory::PhysicalMemory::stats();
    return ok && before.allocated_pages == after.allocated_pages &&
        before.free_pages == after.free_pages;
}

} // namespace YuanxiangOS::Process::ShellWorkerIdentityProbe
#endif
#endif
