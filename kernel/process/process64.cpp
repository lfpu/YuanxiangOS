#include "process.h"
#include "../../sdk/include/graphos/system_query.h"
#include "../fs.h"
#include "../net/link.h"
#include "user_memory.h"
#include "gui_ipc.h"
#include "../loader/user_elf_loader.h"
#include "../loader/elf64.h"
#include "../../sdk/include/graphos/syscall.h"
#include "../memory/physical_memory.h"
#include "../arch/x86/gdt.h"
#include "../port.h"
#if defined(GRAPHOS_USE_LWIP)
#include "../net/ssh_config.h"
#include "../../sdk/include/graphos/ssh.h"
#include "../net/lwip_port/adapter.h"
#include "../net/lwip_port/socket_service.h"
#include "../net/lwip_port/ssh_service_manager.h"
#include "../net/lwip_port/platform.h"
#include "../../sdk/include/graphos/network.h"
#endif

extern "C" void process_enter_user(const GraphOS::Process::UserContext* context);
extern "C" uint8_t stack_top[];

namespace GraphOS {
namespace Process {
namespace {

using Memory::PhysicalMemory;
using Memory::VirtualMemory;
using Memory::AddressSpace;
using Memory::PageSize;

static_assert(sizeof(UserContext) == 144, "Native user context ABI mismatch");
static_assert(__builtin_offsetof(UserContext, rip) == 120, "RIP ABI mismatch");
static_assert(__builtin_offsetof(UserContext, rsp) == 128, "RSP ABI mismatch");
static_assert(__builtin_offsetof(UserContext, rflags) == 136, "RFLAGS ABI mismatch");
static_assert(__builtin_offsetof(Registers, rip) == 136, "Interrupt frame ABI mismatch");
static_assert(sizeof(Registers) == 176, "Interrupt frame size mismatch");

struct Slot {
    ProcessInfo info;
    AddressSpace space;
    UserContext context;
    uintptr_t kernel_stack;
    uintptr_t owned[MaxOwnedPages];
    uint32_t owned_count;
    uint32_t remaining_ticks;
};

Slot slots[MaxProcesses] = {};
Slot* running = nullptr;
uint32_t next_pid = 1;
uint32_t cursor = 0;
volatile uint32_t timer_ticks = 0;
bool initialized = false;
bool interactive_scheduling = false;

Slot* find(uint32_t pid) {
    if (!pid) return nullptr;
    for (uint32_t i = 0; i < MaxProcesses; ++i)
        if (slots[i].info.pid == pid) return &slots[i];
    return nullptr;
}

void clear_bytes(void* pointer, uint32_t bytes) {
    auto* p = static_cast<volatile uint8_t*>(pointer);
    for (uint32_t i = 0; i < bytes; ++i) p[i] = 0;
}

uint64_t disable_interrupts() {
    uint64_t flags;
    asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

void restore_interrupts(uint64_t flags) {
    asm volatile("pushq %0; popfq" : : "r"(flags) : "memory", "cc");
}

bool release_slot(Slot& slot) {
    if (&slot == running) return false;
    if (slot.info.pid) GuiIPC::detach(slot.info.pid);
    if (slot.space.directory && !VirtualMemory::destroy(slot.space)) return false;
    while (slot.owned_count) {
        const uint32_t index = slot.owned_count - 1;
        // Erase private process pages before returning them to the allocator.
        clear_bytes(reinterpret_cast<void*>(slot.owned[index]), PageSize);
        if (!PhysicalMemory::release(slot.owned[index])) return false;
        slot.owned[index] = 0;
        --slot.owned_count;
    }
    if (slot.kernel_stack) {
        if (!PhysicalMemory::release(slot.kernel_stack, KernelStackPages)) return false;
        slot.kernel_stack = 0;
    }
    clear_bytes(&slot, sizeof(slot));
    return true;
}

uintptr_t add_page(Slot& slot, uintptr_t address, bool writable) {
    if (slot.owned_count >= MaxOwnedPages) return 0;
    const uintptr_t physical = PhysicalMemory::allocate();
    if (!physical) return 0;
    clear_bytes(reinterpret_cast<void*>(physical), PageSize);
    if (!VirtualMemory::map(slot.space, address, physical, writable)) {
        PhysicalMemory::release(physical);
        return 0;
    }
    slot.owned[slot.owned_count++] = physical;
    return physical;
}

bool from_user(const Registers* regs) {
    return running && regs && (regs->cs & 3u) == 3u;
}

void save_context(Slot& slot, const Registers& regs) {
    slot.context.r15 = regs.r15;
    slot.context.r14 = regs.r14;
    slot.context.r13 = regs.r13;
    slot.context.r12 = regs.r12;
    slot.context.r11 = regs.r11;
    slot.context.r10 = regs.r10;
    slot.context.r9 = regs.r9;
    slot.context.r8 = regs.r8;
    slot.context.rdi = regs.rdi;
    slot.context.rsi = regs.rsi;
    slot.context.rbp = regs.rbp;
    slot.context.rbx = regs.rbx;
    slot.context.rdx = regs.rdx;
    slot.context.rcx = regs.rcx;
    slot.context.rax = regs.rax;
    slot.context.rip = regs.rip;
    slot.context.rsp = regs.rsp;
    slot.context.rflags = regs.rflags;
}

void stop(State state, StopReason reason, const Registers& regs) {
    save_context(*running, regs);
    running->info.state = state;
    running->info.reason = reason;
}

}

bool Manager::initialize() {
    if (initialized) return true;
    if (!VirtualMemory::ready()) return false;
    constexpr uint16_t divisor = 11932;
    outb(0x43, 0x34);
    outb(0x40, static_cast<uint8_t>(divisor));
    outb(0x40, static_cast<uint8_t>(divisor >> 8));
    outb(0x21, inb(0x21) & 0xFEu);
    initialized = true;
    return true;
}

bool Manager::ready() { return initialized; }
uint32_t Manager::current_pid() { return running ? running->info.pid : 0; }

uint32_t Manager::create_test_process(const uint8_t* code, uint32_t bytes) {
    if (!initialized || running || !code || !bytes || bytes > 16u * PageSize) return 0;
    Slot* slot = nullptr;
    for (uint32_t i = 0; i < MaxProcesses; ++i) {
        if (!slots[i].info.pid) { slot = &slots[i]; break; }
    }
    if (!slot) return 0;
    clear_bytes(slot, sizeof(*slot));
    if (!VirtualMemory::create(slot->space)) return 0;
    slot->kernel_stack = PhysicalMemory::allocate(KernelStackPages);
    if (!slot->kernel_stack) { release_slot(*slot); return 0; }
    clear_bytes(reinterpret_cast<void*>(slot->kernel_stack), KernelStackPages * PageSize);
    uint32_t offset = 0;
    while (offset < bytes) {
        const uintptr_t physical = add_page(*slot, UserImageBase + offset, false);
        if (!physical) { release_slot(*slot); return 0; }
        auto* dest = reinterpret_cast<volatile uint8_t*>(physical);
        const uint32_t count = bytes - offset < PageSize ? bytes - offset : PageSize;
        for (uint32_t i = 0; i < count; ++i) dest[i] = code[offset + i];
        offset += PageSize;
    }
    for (uint32_t i = 1; i <= UserStackPages; ++i) {
        if (!add_page(*slot, UserStackTop - i * PageSize, true)) {
            release_slot(*slot); return 0;
        }
    }
    do {
        if (!next_pid) ++next_pid;
        if (!find(next_pid)) break;
        ++next_pid;
    } while (true);
    slot->info.pid = next_pid++;
    slot->info.state = State::Ready;
    slot->context.rip = UserImageBase;
    slot->context.rsp = UserStackTop;
    slot->context.rflags = 0x202;
    return slot->info.pid;
}

uint32_t Manager::create_elf_process(const void* image, uint32_t bytes) {
    if (!initialized || running) return 0;
    Loader::UserLoadPlan plan = {};
    if (!Loader::UserElfLoader::validate(image, bytes, plan)) return 0;
    if (plan.total_pages > MaxOwnedPages - UserStackPages) return 0;
    Slot* slot = nullptr;
    for (uint32_t i = 0; i < MaxProcesses; ++i) {
        if (!slots[i].info.pid) { slot = &slots[i]; break; }
    }
    if (!slot) return 0;
    clear_bytes(slot, sizeof(*slot));
    if (!VirtualMemory::create(slot->space)) return 0;
    slot->kernel_stack = PhysicalMemory::allocate(KernelStackPages);
    if (!slot->kernel_stack) { release_slot(*slot); return 0; }
    clear_bytes(reinterpret_cast<void*>(slot->kernel_stack), KernelStackPages * PageSize);
    const auto* source = static_cast<const uint8_t*>(image);
    for (uint32_t i = 0; i < plan.segment_count; ++i) {
        const auto& segment = plan.segments[i];
        const bool writable = (segment.flags & ELF64::FlagWrite) != 0;
        for (uint32_t j = 0; j < segment.page_count; ++j) {
            if (!add_page(*slot, segment.first_page + j * PageSize, writable)) {
                release_slot(*slot); return 0;
            }
        }
        // Copy only file-backed bytes. Newly allocated pages are already zeroed.
        uint32_t copied = 0;
        while (copied < segment.file_bytes) {
            const uintptr_t address = segment.address + copied;
            const auto mapping = VirtualMemory::translate(slot->space.directory, address);
            if (!mapping.present || !mapping.user) { release_slot(*slot); return 0; }
            const uint32_t remaining = PageSize - (address & (PageSize - 1u));
            const uint32_t count = segment.file_bytes - copied < remaining ? segment.file_bytes - copied : remaining;
            auto* destination = reinterpret_cast<volatile uint8_t*>(mapping.physical);
            for (uint32_t j = 0; j < count; ++j) destination[j] = source[segment.file_offset + copied + j];
            copied += count;
        }
    }
    for (uint32_t i = 1; i <= UserStackPages; ++i) {
        if (!add_page(*slot, UserStackTop - i * PageSize, true)) {
            release_slot(*slot); return 0;
        }
    }
    do {
        if (!next_pid) ++next_pid;
        if (!find(next_pid)) break;
        ++next_pid;
    } while (true);
    slot->info.pid = next_pid++;
    slot->info.state = State::Ready;
    slot->context.rip = plan.entry;
    // GraphOS SDK enters a non-returning C/C++ function directly.
    // AMD64 System V function entry requires RSP % 16 == 8.
    // The zero-initialized stack supplies a null synthetic return address.
    slot->context.rsp = UserStackTop - sizeof(uint64_t);
    slot->context.rflags = 0x202;
    return slot->info.pid;
}

bool Manager::terminate(uint32_t pid, uint32_t status) {
    Slot* slot = find(pid);
    if (!slot || slot == running || slot->info.state == State::Running) return false;
    if (slot->info.state == State::Exited || slot->info.state == State::Faulted) return true;
    slot->info.exit_code = status;
    slot->info.state = State::Exited;
    slot->info.reason = StopReason::Exit;
    return true;
}

void Manager::wake_gui_waiter(uint32_t pid, int32_t result) {
    const uint64_t flags = disable_interrupts();
    Slot* slot = find(pid);
    if (slot && slot->info.state == State::Blocked && slot->info.reason == StopReason::Blocked) {
        slot->context.rax = static_cast<uint64_t>(static_cast<int64_t>(result));
        slot->info.state = State::Ready;
        slot->info.reason = StopReason::None;
    }
    restore_interrupts(flags);
}
void Manager::service_network_waiters() {
#if defined(GRAPHOS_USE_LWIP)
    namespace N = GraphOS::UserABI::Network;
    namespace S = GraphOS::Net::Sockets;
    const uint64_t flags = disable_interrupts();
    for (auto& slot : slots) {
        if (slot.info.state != State::Blocked || slot.info.reason != StopReason::NetworkWait) continue;
        // The saved syscall arguments remain valid while the process sleeps.
        const uint32_t handle = static_cast<uint32_t>(slot.context.rbx);
        const uint32_t mask = static_cast<uint32_t>(slot.context.rcx);
        const uint32_t deadline = static_cast<uint32_t>(slot.context.rdx);
        int32_t result = S::events(slot.info.pid, handle);
        if (result >= 0) {
            result = static_cast<int32_t>(static_cast<uint32_t>(result) & (mask | N::Disconnected));
            if (!result) {
                if (static_cast<int32_t>(timer_ticks - deadline) < 0) continue;
                result = N::TimedOut;
            }
        }
        slot.context.rax = static_cast<uint64_t>(static_cast<int64_t>(result));
        slot.info.state = State::Ready;
        slot.info.reason = StopReason::None;
    }
    restore_interrupts(flags);
#endif
}

bool Manager::dispatch_one() {
    if (!initialized || running) return false;
    const uint64_t flags = disable_interrupts();
    Slot* chosen = nullptr;
    for (uint32_t i = 0; i < MaxProcesses; ++i) {
        const uint32_t index = (cursor + i) % MaxProcesses;
        if (slots[index].info.state == State::Ready) {
            chosen = &slots[index];
            cursor = (index + 1) % MaxProcesses;
            break;
        }
    }
    if (!chosen) { restore_interrupts(flags); return false; }
    if (!VirtualMemory::activate(chosen->space)) {
        restore_interrupts(flags); return false;
    }
    running = chosen;
    chosen->info.state = State::Running;
    chosen->info.reason = StopReason::None;
    ++chosen->info.dispatches;
    chosen->remaining_ticks = interactive_scheduling ? 1u : DefaultQuantumTicks;
    X86::GDT::set_kernel_stack(chosen->kernel_stack + KernelStackPages * PageSize);
    // Integer-only SDK profile: deny user access to shared x87/MMX/SIMD state.
    // No floating-point/SIMD context switching is provided in this ABI version.
    uint64_t saved_cr0;
    asm volatile("mov %%cr0, %0" : "=r"(saved_cr0));
    const uint64_t restricted_cr0 = saved_cr0 | (1ULL << 3);
    asm volatile("mov %0, %%cr0" : : "r"(restricted_cr0) : "memory");
    process_enter_user(&chosen->context);
    asm volatile("mov %0, %%cr0" : : "r"(saved_cr0) : "memory");
    VirtualMemory::activate_kernel();
    X86::GDT::set_kernel_stack(reinterpret_cast<uintptr_t>(stack_top));
    running = nullptr;
    restore_interrupts(flags);
    return true;
}

bool Manager::inspect(uint32_t pid, ProcessInfo& info) {
    const Slot* slot = find(pid);
    if (!slot) return false;
    info = slot->info;
    return true;
}

bool Manager::reap(uint32_t pid) {
    Slot* slot = find(pid);
    if (!slot || slot == running) return false;
    if (slot->info.state != State::Exited && slot->info.state != State::Faulted) return false;
#if defined(GRAPHOS_USE_LWIP)
    Net::Sockets::release_owner(pid);
    Net::SSHConfig::release_owner(pid);
#endif
    return release_slot(*slot);
}

void Manager::enable_interactive_scheduling() {
    interactive_scheduling = true;
}

bool Manager::handle_input_preemption(Registers* regs) {
    if (!interactive_scheduling || !from_user(regs)) return false;
    stop(State::Ready, StopReason::QuantumExpired, *regs);
    return true;
}

bool Manager::handle_timer(Registers* regs) {
    ++timer_ticks;
    if (!from_user(regs)) return false;
    ++running->info.cpu_ticks;
    if (running->remaining_ticks) --running->remaining_ticks;
    if (running->remaining_ticks) return false;
    stop(State::Ready, StopReason::QuantumExpired, *regs);
    return true;
}

bool Manager::handle_control_call(Registers* regs) {
    if (!from_user(regs)) {
        if (regs) regs->rax = UINT64_MAX;
        return false;
    }
    switch (regs->rax) {
        case 0:
            regs->rax = 0;
            stop(State::Ready, StopReason::Yield, *regs);
            return true;
        case 1:
            if (regs->rbx > UINT32_MAX) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
                return false;
            }
            running->info.exit_code = static_cast<uint32_t>(regs->rbx);
            stop(State::Exited, StopReason::Exit, *regs);
            return true;
        case 2:
            regs->rax = UserABI::Version;
            return false;
        case 3:
            regs->rax = running->info.pid;
            return false;
        case 4: {
            const uint64_t bytes = regs->rcx;
            if (!bytes || bytes > UserABI::MaxLogBytes) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
                return false;
            }
            char buffer[UserABI::MaxLogBytes];
            if (!UserMemory::copy_from_user(running->space, buffer, regs->rbx, bytes)) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::BadAddress));
                return false;
            }
            // Bound serial polling and sanitize control characters in user logs.
            uint32_t written = 0;
            for (; written < bytes; ++written) {
                uint32_t spin = 0;
                while (!(inb(0x3FD) & 0x20u) && spin < 1000u) ++spin;
                if (!(inb(0x3FD) & 0x20u)) break;
                const uint8_t ch = static_cast<uint8_t>(buffer[written]);
                outb(0x3F8, ch >= 32u && ch < 127u ? ch : static_cast<uint8_t>('?'));
            }
            regs->rax = written;
            return false;
        }
        case 5:
            regs->rax = timer_ticks;
            return false;
        case static_cast<uint32_t>(UserABI::Call::WaitEvent): {
            // INT 0x80 is an interrupt gate: readiness check and blocking are
            // atomic against maskable interrupts on the current single CPU.
            const int32_t result = GuiIPC::syscall(running->info.pid, running->space, *regs);
            if (result == UserABI::WouldBlock) {
                regs->rax = 0;
                stop(State::Blocked, StopReason::Blocked, *regs);
                return true;
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(GuiIPC::syscall(running->info.pid, running->space, *regs)));
            return false;
        case static_cast<uint32_t>(UserABI::Call::QueryMemory): {
            namespace Q = UserABI::SystemQuery;
            int32_t result = UserABI::InvalidArgument;
            if (regs->rcx == sizeof(Q::MemoryInfo)) {
                const auto stats = PhysicalMemory::stats();
                const Q::MemoryInfo info = {stats.total_pages, stats.free_pages, stats.reserved_pages, stats.allocated_pages, PageSize};
                result = UserMemory::copy_to_user(running->space, regs->rbx, &info, sizeof(info)) ? 0 : UserABI::BadAddress;
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::QueryProcesses): {
            namespace Q = UserABI::SystemQuery;
            int32_t result = UserABI::InvalidArgument;
            if (regs->rcx == sizeof(Q::ProcessList)) {
                Q::ProcessList list = {};
                static_assert(MaxProcesses <= Q::ProcessCapacity, "Process query capacity");
                for (const auto& slot : slots) {
                    if (!slot.info.pid) continue;
                    auto& entry = list.entries[list.count++];
                    entry.pid = slot.info.pid;
                    entry.state = static_cast<uint32_t>(slot.info.state);
                    entry.cpu_ticks = slot.info.cpu_ticks;
                }
                result = UserMemory::copy_to_user(running->space, regs->rbx, &list, sizeof(list)) ? 0 : UserABI::BadAddress;
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::FileStat):
        case static_cast<uint32_t>(UserABI::Call::FileList):
        case static_cast<uint32_t>(UserABI::Call::FileRead): {
            namespace Q = UserABI::SystemQuery;
            const auto call = static_cast<UserABI::Call>(regs->rax);
            int32_t result = UserABI::InvalidArgument;
            char path[Q::PathCapacity] = {};
            if (regs->rcx != sizeof(path)) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
                return false;
            }
            if (!UserMemory::copy_from_user(running->space, path, regs->rbx, sizeof(path))) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::BadAddress));
                return false;
            }
            unsigned length = 0;
            while (length < sizeof(path) && path[length]) ++length;
            if (!length || length == sizeof(path) || path[0] != '/') {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
                return false;
            }
            const FS::Entry* entry = FS::find(path);
            if (!entry) {
                result = Q::NotFound;
            } else if (call == UserABI::Call::FileRead) {
                if (entry->is_directory) result = Q::IsDirectory;
                else if (regs->rdx <= UINT32_MAX && regs->rdi > 0 && regs->rdi <= Q::ReadCapacity) {
                    FS::Handle handle = {entry, static_cast<uint32_t>(regs->rdx)};
                    uint8_t staging[Q::ReadCapacity] = {};
                    const uint32_t bytes = FS::read(&handle, staging, static_cast<uint32_t>(regs->rdi));
                    result = !bytes || UserMemory::copy_to_user(running->space, regs->rsi, staging, bytes) ? static_cast<int32_t>(bytes) : UserABI::BadAddress;
                }
            } else {
                const bool listing = call == UserABI::Call::FileList;
                const uintptr_t destination = listing ? regs->rsi : regs->rdx;
                const uint64_t capacity = listing ? regs->rdi : regs->rsi;
                if (capacity == sizeof(Q::FileEntry)) {
                    if (listing && !entry->is_directory) result = Q::NotDirectory;
                    else if (listing && regs->rdx >= entry->child_count) result = 0;
                    else {
                        if (listing) entry = &entry->children[regs->rdx];
                        Q::FileEntry info = {};
                        for (unsigned i = 0; i + 1 < sizeof(info.name) && entry->name[i]; ++i) info.name[i] = entry->name[i];
                        info.size = entry->size;
                        info.directory = entry->is_directory ? 1u : 0u;
                        result = UserMemory::copy_to_user(running->space, destination, &info, sizeof(info)) ? (listing ? 1 : 0) : UserABI::BadAddress;
                    }
                }
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
#if defined(GRAPHOS_USE_LWIP)
        case static_cast<uint32_t>(UserABI::Call::SSHServiceStatus): {
            namespace S = GraphOS::Net::SSHService;
            int32_t result = UserABI::PermissionDenied;
            if (GuiIPC::owns_application(running->info.pid, 6u)) {
                result = UserABI::InvalidArgument;
                if (regs->rcx == sizeof(UserABI::SSH::ServiceStatus)) {
                    const auto info = S::status();
                    const UserABI::SSH::ServiceStatus status = {
                        S::deployment_configured() ? 1u : 0u,
                        S::deployment_enabled() ? 1u : 0u,
                        static_cast<uint32_t>(info.state), info.pid, info.port,
                        info.exit_code,
                        (Net::Lwip::ready() && Net::Lwip::connected() && Net::Lwip::address()) ? 1u : 0u
                    };
                    result = UserMemory::copy_to_user(running->space, regs->rbx, &status, sizeof(status)) ? 0 : UserABI::BadAddress;
                }
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::SSHServiceControl): {
            int32_t result = UserABI::PermissionDenied;
            if (GuiIPC::owns_application(running->info.pid, 6u)) {
                if (regs->rbx > 1u || regs->rcx || regs->rdx || regs->rsi || regs->rdi) {
                    result = UserABI::InvalidArgument;
                } else {
                    result = Net::SSHService::request_enabled(regs->rbx != 0) ? 0 : UserABI::InvalidArgument;
                }
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::SSHGetConfiguration): {
            namespace C = GraphOS::Net::SSHConfig;
            static_assert(sizeof(C::Configuration) == sizeof(UserABI::SSH::Configuration), "SSH configuration ABI mismatch");
            C::Configuration staging = {};
            const uint32_t pid = running->info.pid;
            int32_t result = UserABI::InvalidArgument;
            if (regs->rcx == sizeof(staging)) {
                if (!C::peek(pid, staging)) {
                    result = UserABI::PermissionDenied;
                } else if (!UserMemory::copy_to_user(running->space, regs->rbx, &staging, sizeof(staging))) {
                    result = UserABI::BadAddress;
                } else {
                    result = C::consume(pid) ? 0 : UserABI::PermissionDenied;
                }
            }
            clear_bytes(&staging, sizeof(staging));
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::GetRandom): {
            // Bounded hardware RNG primitive. No fixed or clock-based fallback.
            // Keep syscall execution bounded while interrupts are disabled.
            constexpr uint32_t MaxRandomBytes = 256;
            uint8_t random[MaxRandomBytes] = {};
            int32_t result = UserABI::InvalidArgument;
            if (regs->rcx && regs->rcx <= MaxRandomBytes) {
                const uint32_t bytes = static_cast<uint32_t>(regs->rcx);
                if (!graphos_random_bytes(random, bytes)) {
                    result = -5;
                } else if (!UserMemory::copy_to_user(running->space, regs->rbx, random, bytes)) {
                    result = UserABI::BadAddress;
                } else {
                    result = static_cast<int32_t>(bytes);
                }
            }
            volatile uint8_t* clear = random;
            for (uint32_t i = 0; i != MaxRandomBytes; ++i) clear[i] = 0;
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::SocketWait): {
            namespace S = GraphOS::Net::Sockets;
            namespace N = GraphOS::UserABI::Network;
            constexpr uint32_t Allowed = N::Readable | N::Writable | N::Disconnected | N::Acceptable;
            constexpr uint32_t MaxWaitTicks = 60000;
            int32_t result = UserABI::InvalidArgument;
            if (regs->rbx && regs->rbx <= 0x7fffffffu && regs->rcx &&
                (regs->rcx & ~uint64_t(Allowed)) == 0 && regs->rdx <= MaxWaitTicks) {
                const uint32_t mask = static_cast<uint32_t>(regs->rcx);
                result = S::events(running->info.pid, static_cast<uint32_t>(regs->rbx));
                if (result >= 0) {
                    result = static_cast<int32_t>(static_cast<uint32_t>(result) & (mask | N::Disconnected));
                    if (!result && regs->rdx) {
                        regs->rdx = timer_ticks + static_cast<uint32_t>(regs->rdx);
                        regs->rax = 0;
                        stop(State::Blocked, StopReason::NetworkWait, *regs);
                        return true;
                    }
                }
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::SocketListen):
        case static_cast<uint32_t>(UserABI::Call::SocketAccept):
        case static_cast<uint32_t>(UserABI::Call::SocketOpen):
        case static_cast<uint32_t>(UserABI::Call::SocketConnect):
        case static_cast<uint32_t>(UserABI::Call::SocketEvents):
        case static_cast<uint32_t>(UserABI::Call::SocketRead):
        case static_cast<uint32_t>(UserABI::Call::SocketWrite):
        case static_cast<uint32_t>(UserABI::Call::SocketClose): {
            namespace S = GraphOS::Net::Sockets;
            namespace N = GraphOS::UserABI::Network;
            const auto call = static_cast<UserABI::Call>(regs->rax);
            const uint32_t owner = running->info.pid;
            const uint32_t handle = static_cast<uint32_t>(regs->rbx);
            int32_t result = UserABI::InvalidArgument;
            static uint8_t staging[N::MaxTransfer];
            if (call == UserABI::Call::SocketOpen) {
                result = S::open(owner);
            } else if (regs->rbx <= 0x7fffffffu && handle) {
                switch (call) {
                    case UserABI::Call::SocketConnect:
                        if (regs->rcx <= UINT32_MAX && regs->rdx <= UINT16_MAX)
                            result = S::connect(owner, handle, static_cast<uint32_t>(regs->rcx), static_cast<uint16_t>(regs->rdx));
                        break;
                    case UserABI::Call::SocketListen:
                        if (regs->rcx && regs->rcx <= UINT16_MAX)
                            result = S::listen(owner, handle, static_cast<uint16_t>(regs->rcx));
                        break;
                    case UserABI::Call::SocketAccept:
                        result = S::accept(owner, handle);
                        break;
                    case UserABI::Call::SocketEvents:
                        result = S::events(owner, handle);
                        break;
                    case UserABI::Call::SocketClose:
                        result = S::close(owner, handle);
                        break;
                    case UserABI::Call::SocketRead: {
                        if (!regs->rdx || regs->rdx > N::MaxTransfer) break;
                        result = S::peek(owner, handle, staging, static_cast<uint32_t>(regs->rdx));
                        if (result > 0) {
                            if (!UserMemory::copy_to_user(running->space, regs->rcx, staging, static_cast<uint32_t>(result))) {
                                result = UserABI::BadAddress;
                            } else {
                                result = S::consume(owner, handle, static_cast<uint32_t>(result));
                            }
                        }
                        break;
                    }
                    case UserABI::Call::SocketWrite: {
                        if (!regs->rdx || regs->rdx > N::MaxTransfer) break;
                        const uint32_t bytes = static_cast<uint32_t>(regs->rdx);
                        result = S::events(owner, handle);
                        if (result < 0) break;
                        if (!UserMemory::copy_from_user(running->space, staging, regs->rcx, bytes)) {
                            result = UserABI::BadAddress;
                        } else {
                            result = S::write(owner, handle, staging, bytes);
                        }
                        break;
                    }
                    default: break;
                }
            }
            volatile uint8_t* clear = staging;
            for (uint32_t i = 0; i != N::MaxTransfer; ++i) clear[i] = 0;
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::NetworkStatus): {
            using namespace UserABI::Network;
            if (regs->rcx != sizeof(Status)) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
                return false;
            }
            if (!Net::Lwip::ready()) {
                const int32_t error = Net::Link::ready() ? NetworkUnavailable : NoNetworkAdapter;
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(error));
                return false;
            }
            const Status status = {Net::Lwip::address(), Net::Lwip::netmask(),
                                   Net::Lwip::gateway(), Net::Lwip::connected() ? 1u : 0u};
            const bool ok = UserMemory::copy_to_user(running->space, regs->rbx, &status, sizeof(status));
            regs->rax = ok ? 0 : static_cast<uint64_t>(static_cast<int64_t>(UserABI::BadAddress));
            return false;
        }
#endif
        default:
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::NotImplemented));
            return false;
    }
}

bool Manager::handle_user_fault(Registers* regs) {
    if (!from_user(regs)) return false;
    running->info.fault_vector = regs->int_no;
    running->info.fault_error = regs->err_code;
    if (regs->int_no == 14) {
        uintptr_t address;
        asm volatile("mov %%cr2, %0" : "=r"(address));
        running->info.fault_address = address;
    }
    stop(State::Faulted, StopReason::Fault, *regs);
    return true;
}

// V3.2 processor execution acceptance tests.
static bool test_failure(uint32_t line) {
    char message[] = "[PROC] ASSERT FAILED line=0000\r\n";
    for (int i = 29; i >= 26; --i) {
        message[i] = static_cast<char>(48 + line % 10u);
        line /= 10u;
    }
    for (uint32_t i = 0; message[i]; ++i) {
        for (uint32_t spin = 0; spin < 100000u; ++spin) {
            if (inb(0x3FD) & 0x20u) {
                outb(0x3F8, static_cast<uint8_t>(message[i]));
                break;
            }
        }
    }
    return false;
}
bool Manager::self_test() {
    if (!initialized || running) return test_failure(260);
    const auto before = PhysicalMemory::stats();
    // push 42; xor eax,eax; int 80h; pop ebx; mov eax,1; int 80h
    static const uint8_t yield_exit[] = {
        0x6A,0x2A,0x31,0xC0,0xCD,0x80,0x5B,
        0xB8,0x01,0x00,0x00,0x00,0xCD,0x80
    };
    const uint32_t a = create_test_process(yield_exit, sizeof(yield_exit));
    if (!a) return test_failure(268);
    ProcessInfo info = {};
    if (!dispatch_one() || !inspect(a, info) || info.reason != StopReason::Yield || info.state != State::Ready) return test_failure(270);
    if (!dispatch_one() || !inspect(a, info) || info.state != State::Exited || info.exit_code != 42) return test_failure(271);
    if (!reap(a)) return test_failure(272);

    // Two independent processes use the same virtual stack addresses.
    static const uint8_t second_program[] = {
        0x6A,0x63,0x31,0xC0,0xCD,0x80,0x5B,
        0xB8,0x01,0x00,0x00,0x00,0xCD,0x80
    };
    const uint32_t p1 = create_test_process(yield_exit, sizeof(yield_exit));
    const uint32_t p2 = create_test_process(second_program, sizeof(second_program));
    if (!p1 || !p2) return test_failure(281);
    ProcessInfo i1 = {}, i2 = {};
    // Start the isolated round-robin test at p1's actual slot.
    // The earlier single-process test advanced the scheduler cursor.
    // Do not assume that newly allocated slot zero is dispatched first.
    cursor = static_cast<uint32_t>(find(p1) - slots);
    if (!dispatch_one() || !inspect(p1, i1) || i1.reason != StopReason::Yield) return test_failure(283);
    if (!dispatch_one() || !inspect(p2, i2) || i2.reason != StopReason::Yield) return test_failure(284);
    if (!dispatch_one() || !inspect(p1, i1) || i1.state != State::Exited || i1.exit_code != 42) return test_failure(285);
    if (!dispatch_one() || !inspect(p2, i2) || i2.state != State::Exited || i2.exit_code != 99) return test_failure(286);
    if (i1.dispatches != 2 || i2.dispatches != 2) return test_failure(287);
    if (!reap(p1) || !reap(p2)) return test_failure(288);

    // Deliberately non-cooperative user code: JMP $.
    // Only a hardware timer interrupt can return control to the kernel.
    static const uint8_t infinite_loop[] = {0xEB, 0xFE};
    const uint32_t busy = create_test_process(infinite_loop, sizeof(infinite_loop));
    const uint32_t cooperative = create_test_process(yield_exit, sizeof(yield_exit));
    if (!busy || !cooperative) return test_failure(295);
    // Establish a deterministic starting position for the timer test.
    cursor = static_cast<uint32_t>(find(busy) - slots);
    if (!dispatch_one() || !inspect(busy, info)) return test_failure(296);
    if (info.state != State::Ready || info.reason != StopReason::QuantumExpired ||
        info.cpu_ticks != DefaultQuantumTicks) return test_failure(298);
    if (!dispatch_one() || !inspect(cooperative, info) || info.reason != StopReason::Yield) return test_failure(299);
    if (!dispatch_one() || !inspect(busy, info)) return test_failure(300);
    if (info.reason != StopReason::QuantumExpired || info.dispatches != 2 ||
        info.cpu_ticks != 2 * DefaultQuantumTicks) return test_failure(302);
    if (!dispatch_one() || !inspect(cooperative, info) || info.state != State::Exited || info.exit_code != 42) return test_failure(303);
    if (!reap(cooperative)) return test_failure(304);
    // Test-only cancellation after returning to supervisor context.
    Slot* busy_slot = find(busy);
    if (!busy_slot || busy_slot->info.state != State::Ready) return test_failure(307);
    busy_slot->info.state = State::Exited;
    busy_slot->info.reason = StopReason::Exit;
    if (!reap(busy)) return test_failure(310);

    // Attempt to read the supervisor-only kernel at 1 MiB.
    static const uint8_t kernel_read[] = {0xA1,0x00,0x00,0x10,0x00,0x00,0x00,0x00,0x00,0xEB,0xFE};
    const uint32_t b = create_test_process(kernel_read, sizeof(kernel_read));
    if (!b || !dispatch_one() || !inspect(b, info)) return test_failure(315);
    if (info.state != State::Faulted || info.fault_vector != 14 ||
        (info.fault_error & 7u) != 5u || info.fault_address != 0x100000u) return test_failure(317);
    if (!reap(b)) return test_failure(318);

    // CLI must generate a general-protection fault at CPL3.
    static const uint8_t privileged_cli[] = {0xFA,0xEB,0xFE};
    const uint32_t c = create_test_process(privileged_cli, sizeof(privileged_cli));
    if (!c || !dispatch_one() || !inspect(c, info)) return test_failure(323);
    if (info.state != State::Faulted || info.fault_vector != 13 || !reap(c)) return test_failure(324);

    // Write into the read-only user image page.
    // MOV RAX, imm64; MOV byte [RAX], 0x90; JMP $.
    static const uint8_t write_code[] = {0x48,0xB8,0x00,0x00,0x00,0x00,0x80,0x00,0x00,0x00,0xC6,0x00,0x90,0xEB,0xFE};
    const uint32_t d = create_test_process(write_code, sizeof(write_code));
    if (!d || !dispatch_one() || !inspect(d, info)) return test_failure(329);
    if (info.state != State::Faulted || info.fault_vector != 14 ||
        (info.fault_error & 7u) != 7u || info.fault_address != UserImageBase || !reap(d)) return test_failure(331);

    // OUT DX,AL is forbidden by the TSS I/O permissions.
    static const uint8_t port_write[] = {0xBA,0x80,0x00,0x00,0x00,0xEE,0xEB,0xFE};
    const uint32_t e = create_test_process(port_write, sizeof(port_write));
    if (!e || !dispatch_one() || !inspect(e, info)) return test_failure(336);
    if (info.state != State::Faulted || info.fault_vector != 13 || !reap(e)) return test_failure(337);

    // User stack guard page must remain unmapped.
    constexpr uint64_t guard_address = UserStackTop - UserStackPages * PageSize - 4u;
    static const uint8_t guard_read[] = {
        0xA1,
        static_cast<uint8_t>(guard_address),
        static_cast<uint8_t>(guard_address >> 8),
        static_cast<uint8_t>(guard_address >> 16),
        static_cast<uint8_t>(guard_address >> 24),
        static_cast<uint8_t>(guard_address >> 32),
        static_cast<uint8_t>(guard_address >> 40),
        static_cast<uint8_t>(guard_address >> 48),
        static_cast<uint8_t>(guard_address >> 56),
        0xEB,0xFE
    };
    const uint32_t guard = create_test_process(guard_read, sizeof(guard_read));
    if (!guard || !dispatch_one() || !inspect(guard, info)) return test_failure(342);
    if (info.state != State::Faulted || info.fault_vector != 14 ||
        (info.fault_error & 7u) != 4u || info.fault_address != UserStackTop - UserStackPages * PageSize - 4u) return test_failure(344);
    if (!reap(guard)) return test_failure(345);

    // UD2 must terminate only the offending user process.
    static const uint8_t invalid_opcode[] = {0x0F,0x0B,0xEB,0xFE};
    const uint32_t invalid = create_test_process(invalid_opcode, sizeof(invalid_opcode));
    if (!invalid || !dispatch_one() || !inspect(invalid, info)) return test_failure(350);
    if (info.state != State::Faulted || info.fault_vector != 6 || !reap(invalid)) return test_failure(351);

    // FNINIT must trap with #NM while shared floating-point state is disabled.
    static const uint8_t forbidden_fpu[] = {0xDB,0xE3,0xEB,0xFE};
    const uint32_t fpu = create_test_process(forbidden_fpu, sizeof(forbidden_fpu));
    if (!fpu || !dispatch_one() || !inspect(fpu, info)) return test_failure(354);
    if (info.state != State::Faulted || info.fault_vector != 7 || !reap(fpu)) return test_failure(355);

    // Verify the scheduler can still execute a healthy process after both faults.
    const uint32_t healthy = create_test_process(yield_exit, sizeof(yield_exit));
    if (!healthy || !dispatch_one() || !dispatch_one() || !inspect(healthy, info)) return test_failure(359);
    if (info.state != State::Exited || info.exit_code != 42 || !reap(healthy)) return test_failure(360);

    const auto after = PhysicalMemory::stats();
    return before.free_pages == after.free_pages && before.allocated_pages == after.allocated_pages &&
           before.reserved_pages == after.reserved_pages &&
           VirtualMemory::active_directory() == VirtualMemory::kernel_directory() && !current_pid();
}

}
}

namespace GraphOS {
namespace Process {
uint32_t Manager::ticks(){return timer_ticks;}
}
}
