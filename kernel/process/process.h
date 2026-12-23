#ifndef GRAPHOS_PROCESS_H
#define GRAPHOS_PROCESS_H

#include <stdint.h>
#include "../memory/virtual_memory.h"
#include "../idt.h"

namespace GraphOS {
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
    NetworkWait
};

#if defined(__x86_64__)
using UserContext = GraphOS::X86::UserContext64;
#else
struct UserContext {
    uint32_t edi, esi, ebp, ebx, edx, ecx, eax;
    uint32_t eip, esp, eflags;
};
#endif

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

    // Terminate an inactive process from kernel main context.
    static bool terminate(uint32_t pid, uint32_t status);

#if defined(__x86_64__)
    // Resume only a GUI event waiter. The result is returned by its saved syscall.
    static void wake_gui_waiter(uint32_t pid, int32_t result);
    // Evaluate network waiters in kernel main context, never in a device IRQ.
    static void service_network_waiters();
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
