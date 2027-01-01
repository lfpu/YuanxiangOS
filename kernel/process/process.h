#ifndef YUANXIANGOS_PROCESS_H
#define YUANXIANGOS_PROCESS_H

#include <stdint.h>
#include "../memory/virtual_memory.h"
#include "../idt.h"
#include "../vfs/vfs.h"

namespace YuanxiangOS {
namespace Process {

constexpr uint32_t MaxProcesses = 16;
constexpr uint32_t MaxOwnedPages = 256;
constexpr uint32_t KernelStackPages = 4;
constexpr uint32_t UserStackPages = 4;
constexpr uintptr_t UserImageBase = Memory::UserAddressStart;
constexpr uintptr_t UserStackTop = Memory::UserAddressEnd - 4096u;
// Preserve the validated scheduler quantum during kernel initialization.
constexpr uint32_t DefaultQuantumTicks = 5;

enum class State : uint32_t {
    Empty = 0,
    Ready,
    Running,
    Blocked,
    Exited,
    Faulted
};

enum class StopReason : uint32_t {
    None = 0,
    Yield,
    QuantumExpired,
    Exit,
    Fault,
    Blocked,
    NetworkWait,
    TtyWait,
    ShellWorkerStart,
    ServiceProxy,
    TimerWait,
    StorageWait
};

using UserContext = YuanxiangOS::X86::UserContext64;

struct StartupRequest;

struct ProcessInfo {
    uint32_t pid;
    State state;
    StopReason reason;
    uint32_t exit_code;
    uint32_t fault_vector;
    uint32_t fault_error;
    uintptr_t fault_address;
    uint32_t dispatches;
    uint32_t cpu_ticks;
};

class Manager {
public:
    static bool initialize();
    static bool ready();

    // Bootstrap a user process using a bounded flat machine-code image.
    // This is a CPU execution test interface, not the final ELF loader.
    static uint32_t create_test_process(const uint8_t* code, uint32_t bytes);

    // Load a native static ELF ET_EXEC into a private address space.
    static uint32_t create_elf_process(const void* image, uint32_t bytes);

#if defined(__x86_64__)
    // Trusted kernel launch policy: register an ELF process without enqueueing it.
    // ProcessInfo reports Ready during preparation; scheduler Prepared is the execution gate.
    static uint32_t create_elf_process(const void* image, uint32_t bytes, bool deferred);
    // Release the initial execution gate exactly once, after trusted provisioning.
    static bool start_prepared(uint32_t pid);
    // Install a private startup image only while the initial execution gate is held.
    static bool configure_startup(uint32_t pid, const StartupRequest& request);
    // Trusted Prepared-only binding; every endpoint must already belong to pid.
    static bool configure_standard_streams(uint32_t pid, uint32_t input,
                                           uint32_t output, uint32_t error,
                                           bool allow_pipe_master = false);
#endif

    // Terminate an inactive process from kernel main context.
    static bool terminate(uint32_t pid, uint32_t status);

#if defined(__x86_64__)
    // Trusted kernel launch policy only. No user syscall exposes this API.
    static bool grant_capabilities(uint32_t pid, uint32_t capabilities);

    // Explicit trusted launch authorization for the Legacy x87/SSE profile.
    // No user syscall grants this authority; ordinary processes remain integer-only.
    static bool authorize_legacy_fpu(uint32_t pid);

    // Trusted launch policy: configure only before the first user dispatch.
    // No userspace syscall can change or expand the assigned file view.
    static bool configure_file_view(uint32_t pid, const char* root);
    // Trusted main-context read access using the actual caller's file view.
    static Vfs::Result open_redirect_input(uint32_t pid, const char* path, Vfs::FileHandle& handle);

    // Trusted launch policy: supply an already-owned terminal endpoint as
    // the first AMD64 entry argument. Only before the first dispatch.
    static bool configure_tty_endpoint(uint32_t pid, uint32_t endpoint);
    static bool has_capabilities(uint32_t pid, uint32_t required);

    // Publish a generation-bound GUI readiness hint without touching payloads.
    static void notify_gui_waiter(uint32_t pid,uint64_t generation);
    // Evaluate network waiters in kernel main context, never in a device IRQ.
    static void service_network_waiters();

    // BSP-only advisory wake metadata. No process payload access or wake commit.
    struct WakeInfo {
        uint32_t blocked=0;
        uint32_t notified=0;
        uint32_t transitional=0;
        bool has_deadline=false;
        uint32_t remaining_ticks=0;
    };
    static bool inspect_wake_info(WakeInfo& output);

    // Bounded read-only snapshot for trusted BSP kernel main-context transports.
    // Each process payload is protected by its existing management lease.
    static uint32_t snapshot_processes(ProcessInfo* output, uint32_t capacity);
#if defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
    // Trusted diagnostic authorization for one fixed sector of a disposable
    // read-only fixture. No userspace operation can grant this permission.
    static bool configure_storage_probe(uint32_t pid, uint32_t device,
                                        uint64_t media, uint64_t lba);
#endif
#endif
    // Run one ready process for a bounded time slice from kernel main context.
    static bool dispatch_one();
    static void enable_interactive_scheduling();
    static bool handle_input_preemption(Registers* regs);

    // Reclaim an exited/faulted process only after returning to kernel context.
    static bool reap(uint32_t pid);
    static bool inspect(uint32_t pid, ProcessInfo& info);
    static uint32_t current_pid();
    static uint32_t ticks();

    // Hooks called from the architecture interrupt entry path.
    static bool handle_user_fault(Registers* regs);
    static bool handle_timer(Registers* regs);
    static bool handle_control_call(Registers* regs);

    static bool self_test();
};

}
}

#endif
