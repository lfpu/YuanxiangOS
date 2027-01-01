#include "../graphics/boot_presentation_checkpoint.h"
#include "../services/web_configuration.h"
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#include "../services/web_time_fixture.h"
#endif
#include "process.h"
#include "startup_context.h"
#include "standard_streams.h"
#if defined(YUANXIANGOS_SERVICE_MANAGER)
#include "foreground_execution.h"
#endif
#include "smp_scheduler.h"
#include "wait_registry.h"
#include "cpu_execution64.h"
#include "smp_execution_authority.h"
#include "smp_process_lifetime.h"
#include "smp_process_registry.h"
#include "../arch/x86/process_fpu64.h"
#if defined(YUANXIANGOS_SMP_FIXTURE)
#include "smp_service_request.h"
#include "smp_restricted_dispatch64.h"
#include "../platform/smp_user_fixture.h"
#include "../arch/x86/ap_user_context64.h"
#include "../arch/x86/ap_preempt_context64.h"
#include "../arch/x86/ap_preempt_idt64.h"
#include "../platform/smp_local_timer.h"
#include "../platform/apic_probe.h"
#include "smp_restricted_program64.h"
#include "../arch/x86/ap_fpu_preempt_state64.h"
#include "../platform/smp_fpu_fixture.h"

// Assembly entry points provided by the isolated SMP acceptance build.
extern "C" void ap_user_vector226();
extern "C" void ap_runtime_spurious_entry64();
extern "C" void ap_enter_preemptible_user64(const YuanxiangOS::X86::UserContext64*, uintptr_t*);
#endif
#include "capabilities.h"
#if defined(YUANXIANGOS_SERVICE_MANAGER)
#include "../services/service_manager.h"
#include "../storage/virtio_blk.h"
#include "../vfs/vfs.h"
#include "../vfs/descriptor_table.h"
#include "../services/service_audit.h"
#include "../services/logging_service.h"
#include "../../sdk/include/yuanxiangos/service.h"
#include "../../sdk/include/yuanxiangos/file_descriptor.h"
#endif
#include "../platform/clock.h"
#include "../platform/irq.h"
#include "../../sdk/include/yuanxiangos/system_query.h"
#include "../fs.h"
#include "../net/link.h"
#include "user_memory.h"
#include "tty.h"
#include "shell_worker.h"
#include "../../sdk/include/yuanxiangos/tty.h"
#include "gui_ipc.h"
#include "../loader/user_elf_loader.h"
#include "../loader/elf64.h"
#include "../../sdk/include/yuanxiangos/syscall.h"
#include "../memory/physical_memory.h"
#include "../arch/x86/gdt.h"
#include "../arch/x86/process_return_slots64.h"
#include "../platform/cpu_local_access64.h"
#include "../port.h"
#if defined(YUANXIANGOS_USE_LWIP)
#include "../net/ssh_config.h"
#include "../../sdk/include/yuanxiangos/ssh.h"
#include "../net/lwip_port/adapter.h"
#include "../net/lwip_port/socket_service.h"
#include "../net/lwip_port/ssh_service_manager.h"
#include "../net/lwip_port/platform.h"
#include "../../sdk/include/yuanxiangos/network.h"
#endif

extern "C" void process_enter_user(const YuanxiangOS::Process::UserContext* context);
extern "C" uint8_t stack_top[];
extern "C" uint8_t stack_bottom[];

namespace YuanxiangOS {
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
    X86::ProcessFpu64::Context floating_point;
    uintptr_t kernel_stack;
    uintptr_t owned[MaxOwnedPages];
    uint32_t owned_count;
    uint32_t remaining_ticks;
    Smp::TaskHandle scheduler_task;
    Smp::WaitTicket scheduler_wait;
    Smp::WaitRegistry::Ticket event_wait;
    CapabilityMask capabilities;
    StandardStreams standard_streams;
    Smp::ProcessLifetime::Identity lifetime_identity;
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    Vfs::DescriptorTable descriptors;
    // Trusted storage probe authorization, never derived from user arguments.
    Storage::DeviceId storage_device;
    Storage::MediaGeneration storage_media;
    uint64_t storage_lba;
    Storage::VirtioBlk::ReadTicket storage_request;
    uintptr_t storage_destination;
#endif
};

Slot slots[MaxProcesses] = {};
Smp::CpuExecution64<Slot> cpu_execution;
uint32_t next_pid = 1;

// Production scheduling metadata. Initially only the BSP is authorized.
// All access from Manager remains under local IRQ exclusion. Never hold
// the scheduler's internal lock across resource operations or user entry.
static_assert(MaxProcesses == Smp::TaskCapacity);
Smp::Scheduler process_scheduler;
Smp::WaitRegistry process_waits;

#if defined(YUANXIANGOS_SERVICE_MANAGER)
namespace StorageRead = Storage::VirtioBlk;
Smp::WaitRegistry::Key storage_wait_key(const StorageRead::ReadTicket& ticket) noexcept {
    return {Smp::WaitRegistry::Source::Storage,ticket.device,ticket.sequence};
}
void storage_wait_notification(const StorageRead::ReadTicket& ticket) {
    const auto flags=X86::save_and_disable_interrupts();
    process_waits.notify(storage_wait_key(ticket),1u);
    X86::restore_interrupts(flags);
}
#endif

Smp::WaitRegistry::Key tty_wait_key(Tty::Endpoint endpoint) noexcept {
    // TTY endpoint tokens are monotonic and never recycled.
    return {Smp::WaitRegistry::Source::Tty,endpoint,endpoint};
}

void tty_wait_notification(Tty::Endpoint endpoint,uint32_t events) noexcept {
    const auto flags=X86::save_and_disable_interrupts();
    process_waits.notify(tty_wait_key(endpoint),events);
    X86::restore_interrupts(flags);
}

static_assert(Tty::Readable==UserABI::Tty::Readable);
static_assert(Tty::Writable==UserABI::Tty::Writable);
static_assert(Tty::Hangup==UserABI::Tty::Hangup);

#if defined(YUANXIANGOS_USE_LWIP)
Smp::WaitRegistry::Key socket_wait_key(uint32_t handle) noexcept {
    return {Smp::WaitRegistry::Source::Socket,handle,handle >> 4};
}

void socket_wait_notification(uint32_t handle,uint32_t events) noexcept {
    const auto flags=X86::save_and_disable_interrupts();
    process_waits.notify(socket_wait_key(handle),events);
    X86::restore_interrupts(flags);
}

int32_t socket_events(uint32_t owner,uint32_t handle,uint32_t mask) {
    const int32_t result=Net::Sockets::events(owner,handle);
    if (result<0) return result;
    return static_cast<int32_t>(static_cast<uint32_t>(result) & (mask | UserABI::Network::Disconnected));
}
#endif
// Separate execution authority from CPU identity and scheduler metadata.
// The production configuration initially grants only BSP execution.
Smp::ExecutionAuthority process_authority;
Smp::ProcessRegistry process_registry;
#if defined(YUANXIANGOS_SMP_FIXTURE)
Smp::ServiceRequests proxy_requests;
#endif
// Permanent sidecars survive payload clearing and slot reuse.
// Generation counters must never be reset by process reclamation.
Smp::ProcessLifetime process_lifetimes[MaxProcesses];

Smp::ProcessLifetime& lifetime_of(Slot& slot) noexcept {
    return *(process_lifetimes+static_cast<uint32_t>(&slot-slots));
}
// Running task and dispatch ticket now belong to the executing CPU.
bool scheduler_initialized = false;
// Monotonic time is owned by Platform::Clock.
bool initialized = false;
bool interactive_scheduling = false;

// Permanent CPU-local return storage. Initially only the BSP slot is
// prepared. Preparing return storage does not authorize AP scheduling.
namespace ReturnSlots = X86::ProcessReturnSlots64;
ReturnSlots::Slot process_returns[ReturnSlots::Capacity];
Sync::AtomicU32 return_slots_published;

ReturnSlots::Slot* current_return_slot() {
    if (!return_slots_published.load_acquire()) return nullptr;
    const auto identity = Platform::CpuLocal::current_identity();
    if (!identity.valid) return nullptr;
    for (auto& slot : process_returns)
        if (slot.matches(identity.id)) return &slot;
    return nullptr;
}

Smp::CpuExecution64<Slot>::Record* current_execution() {
    const auto identity = Platform::CpuLocal::current_identity();
    return identity.valid ? cpu_execution.resolve(identity.id) : nullptr;
}

bool manager_cpu_authorized() {
    const auto identity=Platform::CpuLocal::current_identity();
    if (!identity.valid || cpu_execution.logical_id(identity.id)!=0) return false;
    const auto flags=X86::save_and_disable_interrupts();
    const bool allowed=process_authority.management_allowed(0);
    X86::restore_interrupts(flags);
    return allowed;
}

Slot* current_running() {
    const auto* execution = current_execution();
    return execution ? execution->running : nullptr;
}

bool interrupts_disabled() {
    uintptr_t flags;
    asm volatile("pushfq; popq %0" : "=r"(flags) :: "memory");
    return !(flags & 0x200u);
}

[[noreturn]] void invalid_process_return() {
    // No trustworthy return stack exists. Do not unwind through an
    // unvalidated pointer or publish the task as ready for another CPU.
    while (true) asm volatile("cli; hlt" ::: "memory");
}

// Acceptance-only lookup. Raw payload access is permitted exclusively
// while AP execution authority is disabled and BSP dispatch is suspended.
Slot* find_quiescent_test_slot(uint32_t pid) {
    if (!pid || !manager_cpu_authorized() || current_running()) return nullptr;
    const auto flags=X86::save_and_disable_interrupts();
    Smp::ExecutionAuthority::Snapshot authority{};
    Smp::ProcessRegistry::Reference reference{};
    Slot* result=nullptr;
    if (process_authority.snapshot(authority) && authority.authorized==1u &&
        !authority.active && !authority.draining && !authority.uncertain &&
        process_registry.acquire_pid(0,pid,reference)) {
        result=slots+reference.index;
        if (!process_registry.release(0,reference)) invalid_process_return();
    }
    X86::restore_interrupts(flags);
    return result;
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

// Execution lookup is performed through the permanent registry index.
// No mutable process payload scan is permitted during scheduler claim.

// Management access owns a payload lease without holding a spinlock
// across service operations. Acquisition and release exclude local IRQs.
// The current BSP task already owns its execution payload; its direct
// capability queries must not attempt to acquire a second lease.
class ManagementLease {
public:
    explicit ManagementLease(uint32_t pid) noexcept {
        const auto flags=X86::save_and_disable_interrupts();
        acquired_=process_registry.acquire_pid(0,pid,reference_);
        X86::restore_interrupts(flags);
    }
    explicit ManagementLease(Slot* slot) noexcept {
        if (!slot) return;
        const auto flags=X86::save_and_disable_interrupts();
        acquired_=process_registry.acquire_index(0,static_cast<uint32_t>(slot-slots),reference_);
        X86::restore_interrupts(flags);
    }
    ~ManagementLease() noexcept {
        if (!acquired_) return;
        const auto flags=X86::save_and_disable_interrupts();
        if (!process_registry.release(0,reference_)) invalid_process_return();
        X86::restore_interrupts(flags);
    }
    ManagementLease(const ManagementLease&)=delete;
    ManagementLease& operator=(const ManagementLease&)=delete;
    explicit operator bool() const noexcept { return acquired_; }
    Slot* get() const noexcept { return acquired_ ? slots+reference_.index : nullptr; }
private:
    Smp::ProcessRegistry::Reference reference_{};
    bool acquired_=false;
};

// Nested lock order: Scheduler -> Registry -> Lifetime.
// This adapter runs under the scheduler lock and local IRQ exclusion.
// Index lookup and generation-bound execution ownership are acquired
// together before touching the selected process payload.
struct PayloadClaim {
    uint32_t cpu;
    Slot*& selected;
    Smp::ProcessLifetime::Lease& lease;
    bool operator()(Smp::TaskHandle task) const noexcept {
        Smp::ProcessRegistry::Reference reference{};
        if (!process_registry.acquire_task(cpu,task,reference)) return false;
        selected=slots+reference.index;
        lease=reference.lease;
        return true;
    }
};

Slot* reserve_empty_slot() noexcept {
    const auto flags=X86::save_and_disable_interrupts();
    for (uint32_t index=0;index<MaxProcesses;++index) {
        Smp::ProcessLifetime::Identity identity{};
        // Reserve permanent metadata before accessing or clearing payload.
        // Live, retiring and quarantined generations are never inspected.
        if (!process_lifetimes[index].reserve(0,identity)) continue;
        auto* slot=slots+index;
        clear_bytes(slot,sizeof(*slot));
        slot->lifetime_identity=identity;
        X86::restore_interrupts(flags);
        return slot;
    }
    X86::restore_interrupts(flags);
    return nullptr;
}

struct PublishProcessIndex {
    Slot& slot;
    bool operator()(Smp::TaskHandle task) const noexcept {
        const uint32_t index=static_cast<uint32_t>(&slot-slots);
        // Complete the payload identity before exposing the registry entry.
        slot.scheduler_task=task;
        if (process_registry.publish(0,index,slot.info.pid,task,
                slot.lifetime_identity,lifetime_of(slot))) return true;
        slot.scheduler_task={};
        return false;
    }
};

bool publish_ready(Slot& slot, bool deferred = false) {
    if (!scheduler_initialized || slot.scheduler_task.generation ||
        !slot.space.directory || !slot.kernel_stack || !slot.info.pid) return false;
    // Initialize a private Legacy image before making the process visible.
    // This does not authorize user floating-point execution.
    if (!slot.floating_point.initialize()) return false;
    // New processes remain pinned to BSP during initial publication.
    const auto flags=X86::save_and_disable_interrupts();
    const bool published=lifetime_of(slot).publish(0,slot.lifetime_identity);
    const bool scheduled=published && process_scheduler.create_if(0,1u,slot.scheduler_task,PublishProcessIndex{slot},deferred);
    X86::restore_interrupts(flags);
    return scheduled;
}

// Raw cleanup requires an exclusive reclamation lease held by its caller.
bool release_slot_payload(Slot& slot) {
    if (&slot == current_running()) return false;
    if (slot.scheduler_task.generation) {
        Smp::TaskSnapshot snapshot{};
        if (!process_scheduler.inspect(slot.scheduler_task, snapshot) ||
            snapshot.state != Smp::TaskState::Terminal || snapshot.cpu != Smp::NoCpu) return false;
    }
    // Revoke authority before any operation that may fail during teardown.
    slot.capabilities = Capability::None;
#if defined(YUANXIANGOS_USE_LWIP)
    if (slot.info.pid) {
        Net::Sockets::release_owner(slot.info.pid);
        Net::SSHConfig::release_owner(slot.info.pid);
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
        Services::WebDeployment::configuration_slot.release_owner(slot.info.pid);
        Services::WebDeployment::fixture_clock.release_owner(slot.info.pid);
#endif
    }
#endif
    // Revoke terminal endpoints before fallible resource reclamation.
    // PID zero is reserved for trusted kernel-owned terminal endpoints.
    if (slot.info.pid) Tty::release_owner(slot.info.pid);
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    if (slot.info.pid) Foreground::release_owner(slot.info.pid);
    // Reclaim file references before destroying the process address space.
    // Preserve the slot on cleanup failure so reclamation can be retried.
    if (slot.storage_request.sequence || slot.storage_destination) return false;
if (Vfs::close_all_descriptors(slot.descriptors) != Vfs::Result::Ok) return false;
    slot.descriptors = {};
#endif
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
    // Metadata retirement is last, after all process-owned resources
    // have been reclaimed successfully. Failed cleanup retains the slot.
    if (slot.scheduler_task.generation && !process_scheduler.retire(slot.scheduler_task)) return false;
    clear_bytes(&slot, sizeof(slot));
    return true;
}

bool release_slot(Slot& slot) {
    if (!manager_cpu_authorized() || &slot==current_running()) return false;
    const auto flags=X86::save_and_disable_interrupts();
    #if defined(YUANXIANGOS_SMP_FIXTURE)
    if (proxy_requests.occupied(slot.scheduler_task)) {
        X86::restore_interrupts(flags);
        return false;
    }
#endif
    bool safe=!slot.scheduler_task.generation;
    if (!safe) {
        Smp::TaskSnapshot snapshot{};
        safe=process_scheduler.inspect(slot.scheduler_task,snapshot) &&
            snapshot.state==Smp::TaskState::Terminal && snapshot.cpu==Smp::NoCpu;
    }
    // Unresolved wait metadata forbids payload reclamation and slot reuse.
    if (slot.event_wait.sequence || process_waits.occupied(slot.scheduler_task)) {
        X86::restore_interrupts(flags);
        return false;
    }
    auto& lifetime=lifetime_of(slot);
    Smp::ProcessLifetime::Lease lease{};
    const uint32_t index=static_cast<uint32_t>(&slot-slots);
    // Published tasks must withdraw their index and acquire exclusive
    // reclamation ownership together. Unpublished construction failures
    // have no registry entry and use the original lifetime rollback.
    const bool acquired=slot.scheduler_task.generation ?
        process_registry.withdraw(0,index,slot.lifetime_identity,safe,lease) :
        lifetime.begin_reclaim(0,slot.lifetime_identity,safe,lease);
    X86::restore_interrupts(flags);
    if (!acquired) return false;
    // No lifetime spinlock is held across device or memory cleanup.
    const bool reclaimed=release_slot_payload(slot);
    const auto finish_flags=X86::save_and_disable_interrupts();
    if (!lifetime.finish_reclaim(0,lease,reclaimed)) invalid_process_return();
    X86::restore_interrupts(finish_flags);
    return reclaimed;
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
    return current_running() && regs && (regs->cs & 3u) == 3u;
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
    const auto action = state == State::Ready ? Smp::StopAction::Ready :
        state == State::Blocked ? Smp::StopAction::Blocked : Smp::StopAction::Terminal;
    auto* execution = current_execution();
    if (!execution || !execution->running || !execution->ticket.generation ||
        !Smp::same_task(execution->ticket.task, execution->running->scheduler_task) ||
        !process_scheduler.begin_stop(execution->ticket, action)) invalid_process_return();
    // The public state records the intended result, but the scheduler
    // retains exclusive Stopping ownership until CR3 and stack departure.
    save_context(*current_running(), regs);
    current_running()->info.state = state;
    current_running()->info.reason = reason;
    if (state == State::Exited || state == State::Faulted) {
        current_running()->capabilities = Capability::None;
        if (current_running()->info.pid) Tty::release_owner(current_running()->info.pid);
    }
}

}

// Assembly entry calls this after saving the six SysV callee-saved
// registers, before constructing the privilege-changing IRETQ frame.
extern "C" uint32_t process_arm_return64(uintptr_t saved_rsp) {
    auto* slot = current_return_slot();
    const auto identity = Platform::CpuLocal::current_identity();
    if (!slot || !identity.valid || !current_running() ||
        current_running()->info.state != State::Running || !current_running()->kernel_stack ||
        VirtualMemory::active_directory() != current_running()->space.directory) return 0;
    const ReturnSlots::StackRange trap{
        current_running()->kernel_stack, current_running()->kernel_stack + KernelStackPages * PageSize};
    return slot->arm(identity.id, current_running()->space.directory, trap,
                     saved_rsp, interrupts_disabled()) ? 1u : 0u;
}

// Called only after the production ISR/IRQ handler has saved the user
// context and requested return to the suspended scheduler caller.
extern "C" uintptr_t process_consume_return64(const Registers* frame) {
    auto* slot = current_return_slot();
    const auto identity = Platform::CpuLocal::current_identity();
    if (!slot || !identity.valid || !current_running() || !frame) return 0;
    if (!current_running()->kernel_stack) return 0;
    const uintptr_t address = reinterpret_cast<uintptr_t>(frame);
    const uintptr_t bottom = current_running()->kernel_stack;
    const uintptr_t top = bottom + KernelStackPages * PageSize;
    if (address < bottom || address >= top || sizeof(Registers) > top-address) return 0;
    if ((frame->cs & 3u) != 3u ||
        current_running()->info.state == State::Running ||
        VirtualMemory::active_directory() != current_running()->space.directory) return 0;
    uintptr_t result = 0;
    if (!slot->consume(identity.id, current_running()->space.directory, address,
                       sizeof(Registers), interrupts_disabled(), result)) return 0;
    return result;
}

bool Manager::initialize() {
    // Initial publication remains a BSP-only boot operation.
    // Never let discovery of an AP imply authorization to initialize or
    // mutate the production process manager.
    const auto cpu = Platform::CpuLocal::current_identity();
    if (!cpu.valid) return false;
    if (cpu_execution.published() && !cpu_execution.authorized(cpu.id)) return false;
    uint32_t apic_base_low, apic_base_high;
    asm volatile("rdmsr" : "=a"(apic_base_low), "=d"(apic_base_high) : "c"(0x1bu));
    if (!(apic_base_low & (1u << 8))) return false;
    if (initialized) return true;
    if (!VirtualMemory::ready()) return false;
    if (!Platform::Clock::initialize()) return false;
    if (!Platform::IrqController::set_enabled(Platform::IrqController::Timer, true)) return false;
    const auto identity = Platform::CpuLocal::current_identity();
    if (!identity.valid) return false;
    if (!return_slots_published.load_acquire()) {
        const ReturnSlots::StackRange scheduler{
            reinterpret_cast<uintptr_t>(stack_bottom), reinterpret_cast<uintptr_t>(stack_top)};
        if (!process_returns[0].prepare(identity.id, scheduler)) return false;
        return_slots_published.store_release(1);
    } else if (!process_returns[0].matches(identity.id)) return false;
    if (!cpu_execution.published()) {
        if (!cpu_execution.prepare(0, identity.id) || !cpu_execution.publish(1u)) return false;
    } else if (cpu_execution.logical_id(identity.id) != 0) return false;
    if (!scheduler_initialized) {
        if (!process_scheduler.initialize(1u) || !process_authority.initialize(1u)) return false;
        Tty::set_event_sink(tty_wait_notification);
#if defined(YUANXIANGOS_SERVICE_MANAGER)
StorageRead::set_read_notification(storage_wait_notification);
#endif
#if defined(YUANXIANGOS_USE_LWIP)
        Net::Sockets::set_event_sink(socket_wait_notification);
#endif
        scheduler_initialized = true;
    }
    initialized = true;
    return true;
}

bool Manager::ready() { return manager_cpu_authorized() && initialized; }
uint32_t Manager::current_pid() { return current_running() ? current_running()->info.pid : 0; }

uint32_t Manager::create_test_process(const uint8_t* code, uint32_t bytes) {
    if (!manager_cpu_authorized() || !initialized || current_running() || !code || !bytes || bytes > 16u * PageSize) return 0;
    Slot* slot=reserve_empty_slot();
    if (!slot) return 0;
    if (!VirtualMemory::create(slot->space)) { release_slot(*slot); return 0; }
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
    // PID identities are never recycled, including after quarantined cleanup.
    // Exhaustion must roll back the unpublished construction, not leak it.
    if (!next_pid) {
        release_slot(*slot);
        return 0;
    }
    const auto pid_flags=X86::save_and_disable_interrupts();
    const bool occupied=process_registry.contains_pid(next_pid);
    X86::restore_interrupts(pid_flags);
    if (occupied) {
        release_slot(*slot);
        return 0;
    }
    slot->info.pid = next_pid++;
    slot->info.state = State::Ready;
    slot->context.rip = UserImageBase;
    slot->context.rsp = UserStackTop;
    slot->context.rflags = 0x202;
    // Publish only after all executable pages, stack, context and PID
    // have been initialized. Failed publication never exposes a task.
    if (!publish_ready(*slot)) {
        slot->info.state = State::Exited;
        release_slot(*slot);
        return 0;
    }
    return slot->info.pid;
}

uint32_t Manager::create_elf_process(const void* image, uint32_t bytes) {
    return create_elf_process(image, bytes, false);
}

uint32_t Manager::create_elf_process(const void* image, uint32_t bytes, bool deferred) {
    if (!manager_cpu_authorized() || !initialized || current_running()) return 0;
    Loader::UserLoadPlan plan = {};
    if (!Loader::UserElfLoader::validate(image, bytes, plan)) return 0;
    if (plan.total_pages > MaxOwnedPages - UserStackPages) return 0;
    Slot* slot=reserve_empty_slot();
    if (!slot) return 0;
    if (!VirtualMemory::create(slot->space)) { release_slot(*slot); return 0; }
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
    // PID identities are never recycled, including after quarantined cleanup.
    // Exhaustion must roll back the unpublished construction, not leak it.
    if (!next_pid) {
        release_slot(*slot);
        return 0;
    }
    const auto pid_flags=X86::save_and_disable_interrupts();
    const bool occupied=process_registry.contains_pid(next_pid);
    X86::restore_interrupts(pid_flags);
    if (occupied) {
        release_slot(*slot);
        return 0;
    }
    slot->info.pid = next_pid++;
    slot->info.state = State::Ready;
    slot->context.rip = plan.entry;
    // YuanxiangOS SDK enters a non-returning C/C++ function directly.
    // AMD64 System V function entry requires RSP % 16 == 8.
    // The zero-initialized stack supplies a null synthetic return address.
    slot->context.rsp = UserStackTop - sizeof(uint64_t);
    slot->context.rflags = 0x202;
    // Publish identity only after complete initialization. Deferred launch
    // registers the process without granting scheduler execution eligibility.
    if (!publish_ready(*slot, deferred)) {
        slot->info.state = State::Exited;
        release_slot(*slot);
        return 0;
    }
    return slot->info.pid;
}

bool Manager::configure_standard_streams(uint32_t pid, uint32_t input,
                                         uint32_t output, uint32_t error, bool allow_pipe_master) {
    if (!manager_cpu_authorized() || !initialized || current_running() || !pid) return false;
    ManagementLease access(pid);
    Slot* slot = access.get();
    if (!access || slot->info.state != State::Ready || slot->info.dispatches) return false;
    Smp::TaskSnapshot snapshot{};
    const auto flags = X86::save_and_disable_interrupts();
    const bool held = process_scheduler.inspect(slot->scheduler_task, snapshot) &&
                      snapshot.state == Smp::TaskState::Prepared;
    X86::restore_interrupts(flags);
    if (!held) return false;
    return slot->standard_streams.bind(pid, input, output, error, allow_pipe_master);
}

bool Manager::configure_startup(uint32_t pid, const StartupRequest& request) {
    if (!manager_cpu_authorized() || !initialized || current_running() || !pid) return false;
    // Reserve the upper stack page for startup data. The active stack grows
    // down from the preceding page, preserving the existing lower guard page.
    constexpr uintptr_t base = UserStackTop - UserABI::StartupMaxBytes;
    constexpr uintptr_t stack = base - sizeof(uint64_t);
    static_assert(UserABI::StartupMaxBytes == PageSize);
    static_assert(UserStackPages >= 3);
    static_assert((stack & 15u) == 8u);
    StartupImage image;
    if (!image.build(request, base)) return false;
    ManagementLease access(pid);
    Slot* slot = access.get();
    if (!access || slot->info.state != State::Ready || slot->info.dispatches ||
        slot->context.rsp != UserStackTop - sizeof(uint64_t) || slot->context.rdi) return false;
    Smp::TaskSnapshot snapshot{};
    const auto flags = X86::save_and_disable_interrupts();
    const bool held = process_scheduler.inspect(slot->scheduler_task, snapshot) &&
                      snapshot.state == Smp::TaskState::Prepared;
    X86::restore_interrupts(flags);
    if (!held) return false;
    if (!UserMemory::copy_to_user(slot->space, base, image.data, sizeof(image.data))) return false;
    // Newly allocated stack pages already contain the synthetic null return.
    slot->context.rsp = stack;
    slot->context.rdi = base;
    return true;
}

bool Manager::start_prepared(uint32_t pid) {
    if (!manager_cpu_authorized() || !initialized || current_running() || !pid) return false;
    const auto flags = X86::save_and_disable_interrupts();
    bool started = false;
    {
        ManagementLease access(pid);
        Slot* slot = access.get();
        if (access && slot->info.state == State::Ready && !slot->info.dispatches) {
            started = process_scheduler.start_prepared(slot->scheduler_task, 0);
        }
    }
    X86::restore_interrupts(flags);
    return started;
}

bool Manager::authorize_legacy_fpu(uint32_t pid) {
    if (!manager_cpu_authorized() || !initialized || current_running() || !pid) return false;
    const uint64_t flags=disable_interrupts();
    ManagementLease access(pid);
    Slot* slot=access.get();
    Smp::TaskSnapshot snapshot;
    const bool granted=bool(access) && slot->info.state==State::Ready && !slot->info.dispatches &&
        process_scheduler.inspect(slot->scheduler_task,snapshot) &&
        snapshot.state==Smp::TaskState::Ready && snapshot.cpu==0 && !snapshot.dispatch_generation &&
        snapshot.affinity==1u && X86::ProcessFpu64::hardware_supported() &&
        X86::FpuContext64::supported_control_state(X86::ProcessFpu64::read_cr4()) &&
        slot->floating_point.authorize(slot->info.dispatches);
    restore_interrupts(flags);
    return granted;
}

bool Manager::configure_tty_endpoint(uint32_t pid, uint32_t endpoint) {
    if (!manager_cpu_authorized() || !initialized || current_running() || !pid || !endpoint) return false;
    ManagementLease access(pid);
    Slot* slot = access.get();
    if (!access || slot->info.state != State::Ready || slot->info.dispatches) return false;
    Tty::EndpointInfo info{};
    if (Tty::inspect(pid, endpoint, info) != Tty::Result::Ok) return false;
    // Reject the versioned startup entry without changing the legacy flat
    // test-process or ELF endpoint provisioning contract.
    if (slot->context.rsp == UserStackTop - UserABI::StartupMaxBytes - sizeof(uint64_t)) return false;
    slot->context.rdi = endpoint;
    return true;
}

bool Manager::grant_capabilities(uint32_t pid, uint32_t capabilities) {
    if (!manager_cpu_authorized() || !initialized || current_running() || !Capability::valid(capabilities)) return false;
    // Authority is assigned only before the first user instruction executes.
    ManagementLease access(pid);
    Slot* slot=access.get();
    if (!access || slot->info.state != State::Ready || slot->info.dispatches ||
        slot->capabilities != Capability::None) return false;
    slot->capabilities = capabilities;
    return true;
}

Vfs::Result Manager::open_redirect_input(uint32_t pid, const char* path, Vfs::FileHandle& handle) {
    handle = Vfs::InvalidHandle;
    if (!manager_cpu_authorized() || !initialized || current_running() || !pid)
        return Vfs::Result::InvalidArgument;
    ManagementLease access(pid);
    Slot* slot = access.get();
    if (!access || !slot || slot->info.state == State::Exited ||
        slot->info.state == State::Faulted || slot->info.state == State::Empty)
        return Vfs::Result::InvalidArgument;
    return Vfs::open_view(slot->descriptors.view, path, handle);
}
bool Manager::configure_file_view(uint32_t pid, const char* root) {
    if (!manager_cpu_authorized()) return false;
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    ManagementLease access(pid);
    Slot* slot=access.get();
    if (!access || slot==current_running()) return false;
    if (!access || slot->info.state != State::Ready ||
        slot->info.dispatches != 0) return false;
    return Vfs::configure_file_view(slot->descriptors, root) == Vfs::Result::Ok;
#else
    (void)pid;
    (void)root;
    return false;
#endif
}

bool Manager::has_capabilities(uint32_t pid, uint32_t required) {
    if (!manager_cpu_authorized()) return false;
    if (!pid) return false;
    // The current CPU already owns its execution payload.
    const auto* running=current_running();
    if (running && running->info.pid==pid) return running->info.state==State::Running &&
        Capability::permits(running->capabilities,required);
    ManagementLease access(pid);
    Slot* slot=access.get();
    if (!access || slot->info.state==State::Empty || slot->info.state==State::Exited ||
        slot->info.state==State::Faulted) return false;
    return Capability::permits(slot->capabilities,required);
}

bool Manager::terminate(uint32_t pid, uint32_t status) {
    if (!manager_cpu_authorized()) return false;
    ManagementLease access(pid);
    Slot* slot=access.get();
    if (!access || slot==current_running()) return false;
    if (!access || slot->info.state == State::Running) return false;
#if defined(YUANXIANGOS_SMP_FIXTURE)
    // Outstanding requests retain their task generation until resolution.
    const auto proxy_flags=X86::save_and_disable_interrupts();
    const bool proxy_busy=proxy_requests.occupied(slot->scheduler_task);
    X86::restore_interrupts(proxy_flags);
    if (proxy_busy) return false;
#endif
    if (slot->info.state != State::Exited && slot->info.state != State::Faulted) {
        if (!process_scheduler.terminate(slot->scheduler_task)) return false;
        const auto wait_flags=X86::save_and_disable_interrupts();
        if (!process_waits.cancel_terminal(0,slot->scheduler_task,true)) invalid_process_return();
#if defined(YUANXIANGOS_SERVICE_MANAGER)
if (slot->storage_request.sequence) {
    StorageRead::ReadState state;
    Storage::Result result;
    uint32_t bytes=0;
    if (!StorageRead::inspect_read(slot->storage_request,state,result,bytes)) invalid_process_return();
    // Quarantine, unlike cancellation, permanently retains backend DMA.
    // The backend holds no process pointer and needs no user address space.
    if (state!=StorageRead::ReadState::Quarantined &&
        !StorageRead::cancel_read(slot->storage_request)) invalid_process_return();
    slot->storage_request={};
    slot->storage_destination=0;
}
#endif
        slot->event_wait={};
        slot->scheduler_wait = {};
        X86::restore_interrupts(wait_flags);
    }
    slot->capabilities = Capability::None;
    if (slot->info.pid) Tty::release_owner(slot->info.pid);
    if (slot->info.state == State::Exited || slot->info.state == State::Faulted) return true;
    slot->info.exit_code = status;
    slot->info.state = State::Exited;
    slot->info.reason = StopReason::Exit;
    return true;
}

#if defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
bool Manager::configure_storage_probe(uint32_t pid,uint32_t device,uint64_t media,uint64_t lba) {
    if (!manager_cpu_authorized() || !device || !media || lba>=8192u) return false;
    ManagementLease access(pid);
    auto* slot=access.get();
    if (!access || slot->info.state!=State::Ready || slot->info.dispatches ||
        slot->storage_device || slot->storage_request.sequence) return false;
    Storage::DeviceInfo info{};
    if (device!=StorageRead::device_id() || !Storage::BlockDevice::inspect(device,info) ||
        !info.online || !info.geometry.read_only || info.geometry.sector_count!=8192u ||
        info.generation!=media) return false;
    slot->storage_device=device;
    slot->storage_media=media;
    slot->storage_lba=lba;
    return true;
}
#endif

void Manager::notify_gui_waiter(uint32_t pid,uint64_t generation) {
    if (!manager_cpu_authorized() || !pid || !generation) return;
    const auto flags=X86::save_and_disable_interrupts();
    process_waits.notify({Smp::WaitRegistry::Source::Ipc,pid,generation},1u);
    X86::restore_interrupts(flags);
}
namespace {
int32_t tty_events(uint32_t owner, uint32_t endpoint, uint32_t mask) {
    namespace T = YuanxiangOS::Process::Tty;
    namespace A = YuanxiangOS::UserABI::Tty;
    T::EndpointInfo info{};
    const auto status = T::inspect(owner, endpoint, info);
    if (status == T::Result::PermissionDenied) return UserABI::PermissionDenied;
    if (status != T::Result::Ok) return A::InvalidHandle;
    uint32_t events = 0;
    if (info.readable_bytes || !info.peer_open) events |= A::Readable;
    if (info.writable_bytes && info.peer_open) events |= A::Writable;
    if (!info.peer_open) events |= A::Hangup;
    return static_cast<int32_t>(events & (mask | A::Hangup));
}

// Serialized scheduler context, never called from a device IRQ.
using WaitEventReader=int32_t (*)(uint32_t,uint32_t,uint32_t);

void service_event_waiters(Smp::WaitRegistry::Source source,StopReason reason,
                           WaitEventReader read_events,int32_t timeout_result) {
    if (!interrupts_disabled()) invalid_process_return();
    for (uint32_t index=0;index<Smp::TaskCapacity;++index) {
        Smp::WaitRegistry::Record record{};
        if (!process_waits.inspect(index,record) || record.key.source!=source) continue;
        const bool timed_out=Smp::WaitRegistry::expired(record,Platform::Clock::ticks());
        if (!record.notified && !timed_out) continue;
        ManagementLease access(record.pid);
        if (!access) continue;
        auto& slot=*access.get();
        if (slot.info.state!=State::Blocked || slot.info.reason!=reason ||
            !Smp::same_task(slot.scheduler_task,record.ticket.task) ||
            !Smp::same_task(slot.event_wait.task,record.ticket.task) ||
            slot.event_wait.sequence!=record.ticket.sequence ||
            !Smp::same_task(slot.scheduler_wait.task,record.wait.task) ||
            slot.scheduler_wait.generation!=record.wait.generation) invalid_process_return();
        // Consume the hint before checking readiness. A later producer
        // can latch another hint without racing this evaluation.
        if (!process_waits.consume_hint(0,record.ticket)) invalid_process_return();
        // GUI readiness is generation-bound and uses an internal positive
        // marker. Its userspace WaitEvent ABI returns zero on success.
        int32_t result=0;
        if (source==Smp::WaitRegistry::Source::Timer) {
            // A notification cannot shorten a relative timer wait.
            if (record.key.object!=record.pid ||
                record.key.generation!=record.dispatch.generation ||
                !record.duration || record.mask!=1u) invalid_process_return();
            if (!timed_out) continue;
        } else if (source==Smp::WaitRegistry::Source::Ipc) {
            result=GuiIPC::wait_ready(record.pid,record.key.generation);
        } else {
            if (!read_events) invalid_process_return();
            result=read_events(record.pid,record.key.object,record.mask);
        }
        if (!result) {
            if (!timed_out) continue;
            result=timeout_result;
        }
        if (source==Smp::WaitRegistry::Source::Ipc && result>0) result=0;
        if (!process_waits.begin_completion(0,record.ticket,record.wait)) invalid_process_return();
        const bool published=process_scheduler.wake_commit(record.wait,0,[&]() noexcept {
            // Retire the wait and clear payload metadata before Ready
            // publication, while scheduler ownership is still exclusive.
            if (!process_waits.finish_completion(0,record.ticket,true)) invalid_process_return();
            slot.event_wait={};
            slot.scheduler_wait={};
            slot.context.rax=static_cast<uint64_t>(static_cast<int64_t>(result));
            slot.info.state=State::Ready;
            slot.info.reason=StopReason::None;
        });
        // A failed scheduler commit leaves the record retryable.
        if (!published && !process_waits.finish_completion(0,record.ticket,false)) invalid_process_return();
    }
}
}

bool Manager::inspect_wake_info(WakeInfo& output) {
    if (!manager_cpu_authorized() || !initialized || current_running()) return false;
    const auto flags=X86::save_and_disable_interrupts();
    const auto snapshot=process_waits.wake_snapshot(Platform::Clock::ticks());
    output={snapshot.blocked,snapshot.notified,snapshot.transitional,
            snapshot.has_deadline,snapshot.remaining_ticks};
    X86::restore_interrupts(flags);
    return true;
}

void Manager::service_network_waiters() {
    if (!manager_cpu_authorized()) return;
#if defined(YUANXIANGOS_USE_LWIP)
    const uint64_t flags=disable_interrupts();
    service_event_waiters(Smp::WaitRegistry::Source::Socket,StopReason::NetworkWait,
                          socket_events,UserABI::Network::TimedOut);
    restore_interrupts(flags);
#endif
}

bool Manager::dispatch_one() {
    if (!manager_cpu_authorized() || !initialized || current_running()) return false;
    const uint64_t flags = disable_interrupts();
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    ShellWorker::poll();
    // Fulfill at most one generation-bound request per scheduler iteration.
    for (uint32_t index=0;index<Smp::TaskCapacity;++index) {
        Smp::WaitRegistry::Record record{};
        if (!process_waits.inspect(index,record) ||
            record.key.source!=Smp::WaitRegistry::Source::Worker || !record.notified) continue;
        {
            ManagementLease access(record.pid);
            if (!access) continue;
            const auto& slot=*access.get();
            if (slot.info.state!=State::Blocked || slot.info.reason!=StopReason::ShellWorkerStart ||
                !Smp::same_task(slot.scheduler_task,record.ticket.task) ||
                !Smp::same_task(slot.event_wait.task,record.ticket.task) ||
                slot.event_wait.sequence!=record.ticket.sequence ||
                !Smp::same_task(slot.scheduler_wait.task,record.wait.task) ||
                slot.scheduler_wait.generation!=record.wait.generation ||
                record.key.object!=record.pid || record.key.generation!=record.dispatch.generation)
                invalid_process_return();
            if (!process_waits.consume_hint(0,record.ticket) ||
                !process_waits.begin_completion(0,record.ticket,record.wait)) invalid_process_return();
        }
        // Completion ownership prevents cancellation or a second launch.
        // Do not retain a management lease across nested Manager calls.
        const int32_t result=ShellWorker::start(record.pid);
        {
            ManagementLease access(record.pid);
            auto* target=access.get();
            if (!access || target->info.state!=State::Blocked ||
                target->info.reason!=StopReason::ShellWorkerStart ||
                !Smp::same_task(target->scheduler_task,record.ticket.task) ||
                !Smp::same_task(target->event_wait.task,record.ticket.task) ||
                target->event_wait.sequence!=record.ticket.sequence ||
                !Smp::same_task(target->scheduler_wait.task,record.wait.task) ||
                target->scheduler_wait.generation!=record.wait.generation) invalid_process_return();
            const bool published=process_scheduler.wake_commit(record.wait,0,[&]() noexcept {
                if (!process_waits.finish_completion(0,record.ticket,true)) invalid_process_return();
                target->event_wait={};
                target->scheduler_wait={};
                target->context.rax=static_cast<uint64_t>(static_cast<int64_t>(result));
                target->info.state=State::Ready;
                target->info.reason=StopReason::None;
            });
            // Worker creation has side effects and cannot be retried as a
            // readiness check. Retain ownership and fail closed on an
            // inconsistent publication rather than launch another worker.
            if (!published) invalid_process_return();
        }
        break;
    }
#endif
    service_event_waiters(Smp::WaitRegistry::Source::Tty,StopReason::TtyWait,
                          tty_events,UserABI::Tty::TimedOut);
    service_event_waiters(Smp::WaitRegistry::Source::Ipc,StopReason::Blocked,
                          nullptr,UserABI::PermissionDenied);
    service_event_waiters(Smp::WaitRegistry::Source::Timer,StopReason::TimerWait,
                          nullptr,0);
#if defined(YUANXIANGOS_SERVICE_MANAGER)
    for (uint32_t index=0;index<Smp::TaskCapacity;++index) {
        Smp::WaitRegistry::Record record{};
        if (!process_waits.inspect(index,record) ||
            record.key.source!=Smp::WaitRegistry::Source::Storage) continue;
        ManagementLease access(record.pid);
        if (!access) continue;
        auto& slot=*access.get();
        if (slot.info.state!=State::Blocked || slot.info.reason!=StopReason::StorageWait ||
            !Smp::same_task(slot.scheduler_task,record.ticket.task) ||
            !Smp::same_task(slot.event_wait.task,record.ticket.task) ||
            slot.event_wait.sequence!=record.ticket.sequence ||
            !Smp::same_task(slot.scheduler_wait.task,record.wait.task) ||
            slot.scheduler_wait.generation!=record.wait.generation ||
            !Smp::WaitRegistry::same_key(record.key,storage_wait_key(slot.storage_request)) ||
            slot.storage_request.media!=slot.storage_media ||
            slot.storage_request.device!=slot.storage_device ||
            !slot.storage_destination) invalid_process_return();
        if (!process_waits.consume_hint(0,record.ticket)) invalid_process_return();
        StorageRead::ReadState state;
        Storage::Result status;
        uint32_t bytes=0;
        if (!StorageRead::inspect_read(slot.storage_request,state,status,bytes)) invalid_process_return();
        if (state==StorageRead::ReadState::Submitted) continue;
        if (state!=StorageRead::ReadState::Completed && state!=StorageRead::ReadState::Quarantined)
            invalid_process_return();
        if (!process_waits.begin_completion(0,record.ticket,record.wait)) invalid_process_return();
        int32_t result=-19;
        if (state==StorageRead::ReadState::Completed) {
            uint8_t staging[Storage::SectorBytes]{};
            if (bytes!=sizeof(staging)) invalid_process_return();
            status=StorageRead::collect_read(slot.storage_request,staging,sizeof(staging));
            if (status==Storage::Result::Ok) {
                result=UserMemory::copy_to_user(slot.space,slot.storage_destination,staging,sizeof(staging)) ?
                    static_cast<int32_t>(sizeof(staging)) : UserABI::BadAddress;
            } else if (status==Storage::Result::Timeout) result=-110;
            else if (status==Storage::Result::IoError) result=-5;
            else if (status==Storage::Result::Unsupported) result=UserABI::NotImplemented;
            else if (status!=Storage::Result::DeviceFailed) invalid_process_return();
        }
        // Collection and user copy must not be repeated after a failed wake.
        const bool published=process_scheduler.wake_commit(record.wait,0,[&]() noexcept {
            if (!process_waits.finish_completion(0,record.ticket,true)) invalid_process_return();
            slot.storage_request={};
            slot.storage_destination=0;
            slot.event_wait={};
            slot.scheduler_wait={};
            slot.context.rax=static_cast<uint64_t>(static_cast<int64_t>(result));
            slot.info.state=State::Ready;
            slot.info.reason=StopReason::None;
        });
        if (!published) invalid_process_return();
    }
#endif
    Smp::DispatchTicket ticket{};
    Smp::ExecutionAuthority::Lease execution_lease;
    if (!process_authority.claim(0,execution_lease)) invalid_process_return();
    Slot* chosen=nullptr;
    Smp::ProcessLifetime::Lease payload_lease{};
    if (!process_scheduler.claim_if(0,ticket,PayloadClaim{0,chosen,payload_lease})) {
        if (!process_authority.depart(0,execution_lease)) invalid_process_return();
        restore_interrupts(flags);
        return false;
    }
    auto* execution = current_execution();
    if (!execution || !chosen || chosen->info.state != State::Ready || execution->ticket.generation)
        invalid_process_return();
    // Keep the CPU's original Legacy register environment private until
    // the claimed process has completely stopped and returned to the scheduler.
    auto& lifetime=lifetime_of(*chosen);
    if (!lifetime.validate(0,payload_lease)) invalid_process_return();
    X86::ProcessFpu64::CpuSession fpu_session;
    if (chosen->floating_point.authorized && !fpu_session.enter(chosen->floating_point)) {
        if (!lifetime.release(0,payload_lease) || !process_scheduler.cancel_claim(ticket) || !process_authority.depart(0,execution_lease)) invalid_process_return();
        restore_interrupts(flags);
        return false;
    }
    if (!VirtualMemory::activate(chosen->space)) {
        if (fpu_session.active() && !fpu_session.leave(chosen->floating_point)) invalid_process_return();
        if (!lifetime.release(0,payload_lease) || !process_scheduler.cancel_claim(ticket) || !process_authority.depart(0,execution_lease)) invalid_process_return();
        restore_interrupts(flags);
        return false;
    }
    execution->ticket = ticket;
    execution->running = chosen;
    chosen->info.state = State::Running;
    chosen->info.reason = StopReason::None;
    ++chosen->info.dispatches;
    chosen->remaining_ticks = interactive_scheduling ? 1u : DefaultQuantumTicks;
    X86::GDT::set_kernel_stack(chosen->kernel_stack + KernelStackPages * PageSize);
    // Default integer-only profile retains #NM protection. Only an
    // explicitly authorized process may use its private Legacy FPU image.
    const uint64_t saved_cr0=X86::ProcessFpu64::read_cr0();
    if (!fpu_session.active()) {
        X86::ProcessFpu64::write_cr0(saved_cr0 | X86::FpuContext64::Cr0TS);
    }
    auto* return_slot = current_return_slot();
    if (!return_slot || return_slot->active()) invalid_process_return();
    process_enter_user(&chosen->context);
    uintptr_t returned_rsp;
    asm volatile("mov %%rsp, %0" : "=r"(returned_rsp) :: "memory");
    const auto identity = Platform::CpuLocal::current_identity();
    if (!identity.valid || current_return_slot() != return_slot ||
        !return_slot->finish(identity.id, returned_rsp, interrupts_disabled())) invalid_process_return();
    if (fpu_session.active()) {
        if (!fpu_session.leave(chosen->floating_point)) invalid_process_return();
    } else X86::ProcessFpu64::write_cr0(saved_cr0);
    VirtualMemory::activate_kernel();
    X86::GDT::set_kernel_stack(reinterpret_cast<uintptr_t>(stack_top));
    if (VirtualMemory::active_directory() != VirtualMemory::kernel_directory() ||
        current_running() != chosen || !Smp::same_task(ticket.task, chosen->scheduler_task)) invalid_process_return();
    Smp::WaitTicket wait{};
    if (!process_scheduler.complete_stop_commit(ticket,wait,[&](const Smp::WaitTicket& prepared) noexcept {
        if ((chosen->info.state==State::Blocked)!=bool(prepared.generation)) invalid_process_return();
        if (chosen->info.reason==StopReason::TtyWait || chosen->info.reason==StopReason::NetworkWait ||
            chosen->info.reason==StopReason::Blocked ||
            chosen->info.reason==StopReason::ShellWorkerStart ||
            chosen->info.reason==StopReason::TimerWait ||
 chosen->info.reason==StopReason::StorageWait) {
            if (!chosen->event_wait.sequence ||
                !process_waits.commit_blocked(0,chosen->event_wait,prepared)) invalid_process_return();
        } else if (chosen->event_wait.sequence) invalid_process_return();
        chosen->scheduler_wait=prepared;
        execution->ticket={};
        execution->running=nullptr;
        // Release payload ownership inside the scheduler publication
        // boundary, after the final process access and CPU-local cleanup.
        if (!lifetime.release(0,payload_lease)) invalid_process_return();
    })) invalid_process_return();
    // Payload ownership was released before scheduler publication.
    // No process payload access is permitted beyond this point.
    // Publish CPU departure only after restoring the kernel environment
    // and clearing all CPU-local references to the stopped process.
    if (!process_authority.depart(0,execution_lease)) invalid_process_return();
    restore_interrupts(flags);
    return true;
}

bool Manager::inspect(uint32_t pid, ProcessInfo& info) {
    if (!manager_cpu_authorized()) return false;
    ManagementLease access(pid);
    Slot* slot = access.get();
    if (!access) return false;
    info = slot->info;
    return true;
}

uint32_t Manager::snapshot_processes(ProcessInfo* output, uint32_t capacity) {
    if (!output || !capacity || !manager_cpu_authorized() || !initialized || current_running()) return 0;
    uint32_t count = 0;
    for (auto& slot : slots) {
        if (count == capacity) break;
        ManagementLease access(&slot);
        if (!access) continue;
        if (!slot.info.pid) continue;
        output[count++] = slot.info;
    }
    return count;
}

bool Manager::reap(uint32_t pid) {
    if (!manager_cpu_authorized()) return false;
    Slot* slot=nullptr;
    {
        ManagementLease access(pid);
        slot=access.get();
        if (!access || slot==current_running()) return false;
        if (slot->info.state!=State::Exited && slot->info.state!=State::Faulted) return false;
        Smp::TaskSnapshot snapshot{};
        if (!process_scheduler.inspect(slot->scheduler_task,snapshot) ||
            snapshot.state!=Smp::TaskState::Terminal || snapshot.cpu!=Smp::NoCpu) return false;
    }
    // Only BSP may retire or reuse slots. A terminal scheduler task
    // cannot acquire another execution lease between validation and withdrawal.
    return release_slot(*slot);
}

void Manager::enable_interactive_scheduling() {
    if (!manager_cpu_authorized()) return;
    interactive_scheduling = true;
}

bool Manager::handle_input_preemption(Registers* regs) {
    if (!from_user(regs) || !interactive_scheduling) return false;
    stop(State::Ready, StopReason::QuantumExpired, *regs);
    return true;
}

bool Manager::handle_timer(Registers* regs) {
    // Platform interrupt dispatch has already advanced the clock.
    if (!from_user(regs)) return false;
    ++current_running()->info.cpu_ticks;
    if (current_running()->remaining_ticks) --current_running()->remaining_ticks;
    if (current_running()->remaining_ticks) return false;
    stop(State::Ready, StopReason::QuantumExpired, *regs);
    return true;
}

bool Manager::handle_control_call(Registers* regs) {
    if (!manager_cpu_authorized()) return false;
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
            current_running()->info.exit_code = static_cast<uint32_t>(regs->rbx);
            stop(State::Exited, StopReason::Exit, *regs);
            return true;
        case 2:
            regs->rax = UserABI::Version;
            return false;
        case 3:
            regs->rax = current_running()->info.pid;
            return false;
        case 4: {
            const uint64_t bytes = regs->rcx;
            if (!bytes || bytes > UserABI::MaxLogBytes) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
                return false;
            }
            char buffer[UserABI::MaxLogBytes];
            if (!UserMemory::copy_from_user(current_running()->space, buffer, regs->rbx, bytes)) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::BadAddress));
                return false;
            }
            // Preserve syscall 4 validation and synchronous partial-write ABI.
#if defined(YUANXIANGOS_SERVICE_MANAGER)
            regs->rax = Services::Logging::write_user(buffer, static_cast<uint32_t>(bytes));
#else
            uint32_t written = 0;
            for (; written < bytes; ++written) {
                uint32_t spin = 0;
                while (!(inb(0x3FD) & 0x20u) && spin < 1000u) ++spin;
                if (!(inb(0x3FD) & 0x20u)) break;
                const uint8_t ch = static_cast<uint8_t>(buffer[written]);
                outb(0x3F8, ch >= 32u && ch < 127u ? ch : static_cast<uint8_t>('?'));
            }
            regs->rax = written;
#endif
            return false;
        }
        case 5:
            regs->rax = Platform::Clock::ticks();
            return false;
    #if defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
// Internal diagnostic call, deliberately absent from the public SDK ABI.
// A trusted boot probe grants exactly one device/media/LBA tuple.
case 0x7fff0001u: {
    auto& slot=*current_running();
    int32_t result=UserABI::PermissionDenied;
    if (slot.storage_device && slot.storage_media) {
        result=UserABI::InvalidArgument;
        if (regs->rbx && regs->rcx==Storage::SectorBytes &&
            !regs->rdx && !regs->rsi && !regs->rdi) {
            auto* execution=current_execution();
            if (!execution || !interrupts_disabled() || slot.event_wait.sequence ||
                slot.storage_request.sequence || slot.storage_destination) invalid_process_return();
            const auto submitted=StorageRead::submit_read(slot.storage_device,slot.storage_media,
                slot.storage_lba,1,slot.storage_request);
            if (submitted==Storage::Result::Ok) {
                if (!process_waits.arm(0,slot.info.pid,execution->ticket,
                    storage_wait_key(slot.storage_request),1u,Platform::Clock::ticks(),0,slot.event_wait)) {
                    StorageRead::ReadState state;
                    Storage::Result status;
                    uint32_t bytes=0;
                    if (!StorageRead::inspect_read(slot.storage_request,state,status,bytes)) invalid_process_return();
                    if (state!=StorageRead::ReadState::Quarantined &&
                        !StorageRead::cancel_read(slot.storage_request)) invalid_process_return();
                    slot.storage_request={};
                    result=UserABI::WouldBlock;
                } else {
                    slot.storage_destination=regs->rbx;
                    // A failed hardware publication may already have produced
                    // a terminal result before the wait was armed.
                    StorageRead::ReadState state;
                    Storage::Result status;
                    uint32_t bytes=0;
                    if (!StorageRead::inspect_read(slot.storage_request,state,status,bytes)) invalid_process_return();
                    if (state!=StorageRead::ReadState::Submitted)
                        process_waits.notify(storage_wait_key(slot.storage_request),1u);
                    regs->rax=0;
                    stop(State::Blocked,StopReason::StorageWait,*regs);
                    return true;
                }
            } else if (submitted==Storage::Result::Busy) result=UserABI::WouldBlock;
            else if (submitted==Storage::Result::DeviceFailed || submitted==Storage::Result::NoDevice) result=-19;
            else if (submitted==Storage::Result::IoError) result=-5;
        }
    }
    regs->rax=static_cast<uint64_t>(static_cast<int64_t>(result));
    return false;
}
#endif
case static_cast<uint32_t>(UserABI::Call::SleepTicks): {
        if (regs->rbx>UserABI::MaxSleepTicks || regs->rcx || regs->rdx || regs->rsi || regs->rdi) {
            regs->rax=static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
            return false;
        }
        regs->rax=0;
        if (!regs->rbx) return false;
        auto& slot=*current_running();
        auto* execution=current_execution();
        if (!execution || !interrupts_disabled() || slot.event_wait.sequence) invalid_process_return();
        const Smp::WaitRegistry::Key key{Smp::WaitRegistry::Source::Timer,
                                         slot.info.pid,execution->ticket.generation};
        if (!process_waits.arm(0,slot.info.pid,execution->ticket,key,1u,
                               Platform::Clock::ticks(),static_cast<uint32_t>(regs->rbx),slot.event_wait)) {
            regs->rax=static_cast<uint64_t>(static_cast<int64_t>(UserABI::WouldBlock));
            return false;
        }
        stop(State::Blocked,StopReason::TimerWait,*regs);
        return true;
    }
        case static_cast<uint32_t>(UserABI::Call::WaitEvent): {
            auto& slot=*current_running();
            int32_t result=GuiIPC::syscall(slot.info.pid,slot.space,*regs);
            if (result==UserABI::WouldBlock) {
                auto* execution=current_execution();
                const uint64_t generation=GuiIPC::wait_generation(slot.info.pid);
                if (!execution || !interrupts_disabled() || slot.event_wait.sequence) invalid_process_return();
                if (!generation) result=UserABI::PermissionDenied;
                else if (!process_waits.arm(0,slot.info.pid,execution->ticket,
                         {Smp::WaitRegistry::Source::Ipc,slot.info.pid,generation},
                         1u,Platform::Clock::ticks(),0,slot.event_wait)) {
                    result=UserABI::WouldBlock;
                } else {
                    const int32_t ready=GuiIPC::wait_ready(slot.info.pid,generation);
                    if (!ready) {
                        regs->rax=0;
                        stop(State::Blocked,StopReason::Blocked,*regs);
                        return true;
                    }
                    if (!process_waits.cancel_arm(0,slot.event_wait)) invalid_process_return();
                    slot.event_wait={};
                    result=ready>0 ? 0 : ready;
                }
            }
            regs->rax=static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(GuiIPC::syscall(current_running()->info.pid, current_running()->space, *regs)));
            return false;
        case static_cast<uint32_t>(UserABI::Call::QueryMemory): {
            namespace Q = UserABI::SystemQuery;
            int32_t result = UserABI::InvalidArgument;
            if (regs->rcx == sizeof(Q::MemoryInfo)) {
                const auto stats = PhysicalMemory::stats();
                const Q::MemoryInfo info = {stats.total_pages, stats.free_pages, stats.reserved_pages, stats.allocated_pages, PageSize};
                result = UserMemory::copy_to_user(current_running()->space, regs->rbx, &info, sizeof(info)) ? 0 : UserABI::BadAddress;
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::ShellWorkerOpen): {
#if defined(YUANXIANGOS_SERVICE_MANAGER)
        if (regs->rbx || regs->rcx || regs->rdx || regs->rsi || regs->rdi) {
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
            return false;
        }
        // Only the authenticated deployment's SSH service or the verified
        // local management Terminal may request the fixed internal worker.
        const uint32_t owner = current_running()->info.pid;
        bool authorized = Capability::permits(current_running()->capabilities, Capability::ServiceInspect | Capability::ApplicationLaunch);
#if defined(YUANXIANGOS_USE_LWIP)
        const auto ssh = Net::SSHService::status();
        authorized = authorized || (ssh.pid == owner && ssh.state == Net::SSHService::State::Running);
#endif
        if (!authorized) {
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::PermissionDenied));
            return false;
        }
        auto& slot=*current_running();
        auto* execution=current_execution();
        if (!execution || !interrupts_disabled() || slot.event_wait.sequence) invalid_process_return();
        const Smp::WaitRegistry::Key key{Smp::WaitRegistry::Source::Worker,owner,execution->ticket.generation};
        if (!process_waits.arm(0,owner,execution->ticket,key,1u,
                               Platform::Clock::ticks(),0,slot.event_wait)) {
            regs->rax=static_cast<uint64_t>(static_cast<int64_t>(UserABI::Tty::Busy));
            return false;
        }
        // The request itself is the work notification. Latch it before
        // stopping; only the main-context consumer may launch the ELF.
        if (process_waits.notify(key,1u)!=1) invalid_process_return();
        regs->rax = 0;
        stop(State::Blocked, StopReason::ShellWorkerStart, *regs);
        return true;
#else
        regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::NotImplemented));
        return false;
#endif
    }
    case static_cast<uint32_t>(UserABI::Call::ApplicationSubmit):
    case static_cast<uint32_t>(UserABI::Call::ApplicationInspect):
    case static_cast<uint32_t>(UserABI::Call::ApplicationCancel):
    case static_cast<uint32_t>(UserABI::Call::ApplicationRelease):
    case static_cast<uint32_t>(UserABI::Call::ApplicationCommandAt): {
        int32_t result = UserABI::NotImplemented;
#if defined(YUANXIANGOS_SERVICE_MANAGER)
        namespace A = UserABI::Process;
        auto& slot = *current_running();
        const uint32_t owner = slot.info.pid;
        result = UserABI::PermissionDenied;
        if (Capability::permits(slot.capabilities, Capability::ApplicationLaunch) ||
            Capability::permits(slot.capabilities, Capability::CliApplicationLaunch)) {
            result = UserABI::InvalidArgument;
            if (!regs->rsi && !regs->rdi) {
                switch (static_cast<UserABI::Call>(regs->rax)) {
                case UserABI::Call::ApplicationSubmit: {
                    A::LaunchRequest request{};
                    if (regs->rcx != sizeof(request) || regs->rdx) break;
                    result = UserMemory::copy_from_user(slot.space, &request, regs->rbx, sizeof(request)) ?
                        Foreground::submit(owner, request) : UserABI::BadAddress;
                    break;
                }
                case UserABI::Call::ApplicationInspect: {
                    A::LaunchInfo info{};
                    if (!regs->rbx || regs->rbx > 0x7fffffffu || regs->rdx != sizeof(info)) break;
                    result = Foreground::inspect(owner, static_cast<uint32_t>(regs->rbx), info);
                    if (!result && !UserMemory::copy_to_user(slot.space, regs->rcx, &info, sizeof(info)))
                        result = UserABI::BadAddress;
                    break;
                }
                case UserABI::Call::ApplicationCancel:
                case UserABI::Call::ApplicationRelease:
                    if (!regs->rbx || regs->rbx > 0x7fffffffu || regs->rcx || regs->rdx) break;
                    result = regs->rax == static_cast<uint32_t>(UserABI::Call::ApplicationCancel) ?
                        Foreground::request_cancel(owner, static_cast<uint32_t>(regs->rbx)) :
                        Foreground::request_release(owner, static_cast<uint32_t>(regs->rbx));
                    break;
                case UserABI::Call::ApplicationCommandAt: {
                    A::CommandInfo info{};
                    if (regs->rbx > A::MaxCommands || regs->rdx != sizeof(info)) break;
                    result = Foreground::command_at(owner, static_cast<uint32_t>(regs->rbx), info);
                    if (result > 0 && !UserMemory::copy_to_user(slot.space, regs->rcx, &info, sizeof(info)))
                        result = UserABI::BadAddress;
                    break;
                }
                default: break;
                }
            }
        }
#endif
        regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
        return false;
    }
    case static_cast<uint32_t>(UserABI::Call::StandardWait):
    case static_cast<uint32_t>(UserABI::Call::TtyWait): {
        namespace A = YuanxiangOS::UserABI::Tty;
        namespace S = YuanxiangOS::UserABI::Stdio;
        uint32_t endpoint = 0;
        if (regs->rax == static_cast<uint32_t>(UserABI::Call::StandardWait)) {
            if (regs->rbx >= S::Count || !regs->rcx || regs->rcx > A::WaitMask ||
                regs->rdx > A::MaxWaitTicks || regs->rsi || regs->rdi) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
                return false;
            }
            endpoint = current_running()->standard_streams.resolve(
                static_cast<uint32_t>(regs->rbx), static_cast<uint32_t>(regs->rcx));
            if (!endpoint) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(S::InvalidDescriptor));
                return false;
            }
        } else if (regs->rbx && regs->rbx <= A::MaxEndpoint) {
            endpoint = static_cast<uint32_t>(regs->rbx);
        }
        int32_t result = UserABI::InvalidArgument;
        if (endpoint && regs->rcx &&
            regs->rcx <= A::WaitMask && regs->rdx <= A::MaxWaitTicks &&
            !regs->rsi && !regs->rdi) {
            result = tty_events(current_running()->info.pid, endpoint,
                                static_cast<uint32_t>(regs->rcx));
            if (!result) {
                if (regs->rdx) {
                    auto* execution=current_execution();
                    auto& slot=*current_running();
                    const uint32_t mask=static_cast<uint32_t>(regs->rcx);
                    if (!execution || !interrupts_disabled() || slot.event_wait.sequence) invalid_process_return();
                    if (!process_waits.arm(0,slot.info.pid,execution->ticket,tty_wait_key(endpoint),
                                           mask | A::Hangup,Platform::Clock::ticks(),
                                           static_cast<uint32_t>(regs->rdx),slot.event_wait)) {
                        result=A::Busy;
                    } else {
                        // Register before rechecking the level. Notifications arriving
                        // before scheduler publication remain latched while Armed.
                        result=tty_events(slot.info.pid,endpoint,mask);
                        if (!result) {
                            regs->rax=0;
                            stop(State::Blocked,StopReason::TtyWait,*regs);
                            return true;
                        }
                        if (!process_waits.cancel_arm(0,slot.event_wait)) invalid_process_return();
                        slot.event_wait={};
                    }
                } else result=UserABI::WouldBlock;
            }
        }
        regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
        return false;
    }
    case static_cast<uint32_t>(UserABI::Call::StandardRead):
    case static_cast<uint32_t>(UserABI::Call::StandardWrite):
    case static_cast<uint32_t>(UserABI::Call::StandardClose):
    case static_cast<uint32_t>(UserABI::Call::TtyRead):
    case static_cast<uint32_t>(UserABI::Call::TtyWrite):
    case static_cast<uint32_t>(UserABI::Call::TtyInspect):
    case static_cast<uint32_t>(UserABI::Call::TtyResize):
    case static_cast<uint32_t>(UserABI::Call::TtyClose): {
        namespace T = YuanxiangOS::Process::Tty;
        namespace A = YuanxiangOS::UserABI::Tty;
        static_assert(T::TransferCapacity == A::TransferCapacity);
        static_assert(T::QueueCapacity == A::QueueCapacity);
        static_assert(T::MaxEndpointToken == A::MaxEndpoint);
        static_assert(T::MaxColumns == A::MaxColumns && T::MaxRows == A::MaxRows);
        const auto map_error = [](T::Result status) -> int32_t {
            switch (status) {
            case T::Result::Ok: return 0;
            case T::Result::InvalidArgument: return UserABI::InvalidArgument;
            case T::Result::InvalidEndpoint: return A::InvalidHandle;
            case T::Result::PermissionDenied: return UserABI::PermissionDenied;
            case T::Result::CapacityExceeded: return A::CapacityExceeded;
            case T::Result::WouldBlock: return UserABI::WouldBlock;
            case T::Result::PeerClosed: return A::PeerClosed;
            case T::Result::Busy: return A::Busy;
            }
            return UserABI::InvalidArgument;
        };
        namespace S = YuanxiangOS::UserABI::Stdio;
        auto call = static_cast<UserABI::Call>(regs->rax);
        T::Endpoint endpoint = 0;
        if (call == UserABI::Call::StandardRead || call == UserABI::Call::StandardWrite ||
            call == UserABI::Call::StandardClose) {
            if (regs->rbx >= S::Count || regs->rsi || regs->rdi ||
                (call == UserABI::Call::StandardClose && (regs->rcx || regs->rdx))) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::InvalidArgument));
                return false;
            }
            auto& slot = *current_running();
            const uint32_t descriptor = static_cast<uint32_t>(regs->rbx);
            if (call == UserABI::Call::StandardClose) {
                const int32_t closed = map_error(slot.standard_streams.close(slot.info.pid, descriptor));
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(closed));
                return false;
            }
            const bool reading = call == UserABI::Call::StandardRead;
            endpoint = slot.standard_streams.resolve(descriptor, reading ? S::Readable : S::Writable);
            if (!endpoint) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(S::InvalidDescriptor));
                return false;
            }
            call = reading ? UserABI::Call::TtyRead : UserABI::Call::TtyWrite;
        } else if (regs->rbx && regs->rbx <= T::MaxEndpointToken) {
            endpoint = static_cast<T::Endpoint>(regs->rbx);
        }
        int32_t result = UserABI::InvalidArgument;
        if (endpoint && !regs->rsi && !regs->rdi) {
            const uint32_t owner = current_running()->info.pid;
            T::EndpointInfo info{};
            const auto access = T::inspect(owner, endpoint, info);
            result = map_error(access);
            if (access == T::Result::Ok) {
                result = UserABI::InvalidArgument;
                switch (call) {
                case UserABI::Call::TtyRead: {
                    if (regs->rdx > T::TransferCapacity) break;
                    uint8_t staging[T::TransferCapacity]{};
                    uint32_t transferred = 0;
                    const auto status = T::peek(owner, endpoint, staging, static_cast<uint32_t>(regs->rdx), transferred);
                    result = map_error(status);
                    if (status == T::Result::Ok && transferred) {
                        if (!UserMemory::copy_to_user(current_running()->space, regs->rcx, staging, transferred)) {
                            result = UserABI::BadAddress;
                        } else {
                            const auto committed = T::consume(owner, endpoint, transferred);
                            result = committed == T::Result::Ok ? static_cast<int32_t>(transferred) : map_error(committed);
                        }
                    }
                    clear_bytes(staging, sizeof(staging));
                    break;
                }
                case UserABI::Call::TtyWrite: {
                    if (regs->rdx > T::TransferCapacity) break;
                    const uint32_t bytes = static_cast<uint32_t>(regs->rdx);
                    uint8_t staging[T::TransferCapacity]{};
                    uint32_t transferred = 0;
                    if (bytes && !UserMemory::copy_from_user(current_running()->space, staging, regs->rcx, bytes)) {
                        result = UserABI::BadAddress;
                    } else {
                        const auto status = T::write(owner, endpoint, staging, bytes, transferred);
                        result = status == T::Result::Ok ? static_cast<int32_t>(transferred) : map_error(status);
                    }
                    clear_bytes(staging, sizeof(staging));
                    break;
                }
                case UserABI::Call::TtyInspect: {
                    if (regs->rdx != sizeof(A::EndpointInfo)) break;
                    const A::EndpointInfo output = {info.endpoint,
                        info.side == T::Side::Master ? A::Master : A::Slave,
                        info.readable_bytes, info.writable_bytes, info.peer_open ? 1u : 0u,
                        info.dimensions.columns, info.dimensions.rows, 0u, info.resize_sequence};
                    result = UserMemory::copy_to_user(current_running()->space, regs->rcx, &output, sizeof(output)) ? 0 : UserABI::BadAddress;
                    break;
                }
                case UserABI::Call::TtyResize:
                    if (regs->rcx <= T::MaxColumns && regs->rdx <= T::MaxRows)
                        result = map_error(T::resize(owner, endpoint, {static_cast<uint32_t>(regs->rcx), static_cast<uint32_t>(regs->rdx)}));
                    break;
                case UserABI::Call::TtyClose:
                    if (!regs->rcx && !regs->rdx) result = map_error(T::close(owner, endpoint));
                    break;
                default: break;
                }
            }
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
                for (auto& slot : slots) {
                    // Current execution already owns its payload. Other
                    // process snapshots require a management lease.
                    ManagementLease access(&slot);
                    if (!access && &slot!=current_running()) continue;
                    if (!slot.info.pid) continue;
                    auto& entry = list.entries[list.count++];
                    entry.pid = slot.info.pid;
                    entry.state = static_cast<uint32_t>(slot.info.state);
                    entry.cpu_ticks = slot.info.cpu_ticks;
                }
                result = UserMemory::copy_to_user(current_running()->space, regs->rbx, &list, sizeof(list)) ? 0 : UserABI::BadAddress;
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
            if (!UserMemory::copy_from_user(current_running()->space, path, regs->rbx, sizeof(path))) {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(UserABI::BadAddress));
                return false;
            }
            unsigned length = 0;
            while (length < sizeof(path) && path[length]) ++length;
            if (!length || length == sizeof(path) || path[0] != '/') {
                regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
                return false;
            }
#if defined(YUANXIANGOS_SERVICE_MANAGER)
            // Preserve the existing bounded, read-only user ABI over VFS.
            namespace V = YuanxiangOS::Vfs;
            const auto map_error = [](V::Result status) -> int32_t {
                switch (status) {
                    case V::Result::Ok: return 0;
                    case V::Result::InvalidArgument:
                    case V::Result::NotFound: return Q::NotFound;
                    case V::Result::NotDirectory: return Q::NotDirectory;
                    case V::Result::IsDirectory: return Q::IsDirectory;
                    case V::Result::Busy: return UserABI::WouldBlock;
                    case V::Result::ReadOnly: return -30;
                    case V::Result::CapacityExceeded: return -28;
                    case V::Result::InvalidHandle: return -9;
                    case V::Result::Unsupported: return UserABI::NotImplemented;
                    case V::Result::DeviceFailed: return -19;
                    case V::Result::IoError: return -5;
                }
                return -5;
            };
            V::NodeInfo node{};
            auto status = V::stat_view(current_running()->descriptors.view, path, node);
            if (status != V::Result::Ok) {
                result = map_error(status);
            } else if (call == UserABI::Call::FileRead) {
                if (node.directory) result = Q::IsDirectory;
                else if (regs->rdx <= UINT32_MAX && regs->rdi > 0 && regs->rdi <= Q::ReadCapacity) {
                    uint8_t staging[Q::ReadCapacity] = {};
                    uint32_t bytes = 0;
                    status = V::read_view(current_running()->descriptors.view, path, regs->rdx, staging, static_cast<uint32_t>(regs->rdi), bytes);
                    if (status != V::Result::Ok) result = map_error(status);
                    else result = !bytes || UserMemory::copy_to_user(current_running()->space, regs->rsi, staging, bytes) ? static_cast<int32_t>(bytes) : UserABI::BadAddress;
                }
            } else {
                const bool listing = call == UserABI::Call::FileList;
                const uintptr_t destination = listing ? regs->rsi : regs->rdx;
                const uint64_t capacity = listing ? regs->rdi : regs->rsi;
                if (capacity == sizeof(Q::FileEntry)) {
                    bool present = true;
                    if (listing) {
                        if (!node.directory) status = V::Result::NotDirectory;
                        else if (regs->rdx > UINT32_MAX) present = false;
                        else status = V::list_view(current_running()->descriptors.view, path, static_cast<uint32_t>(regs->rdx), node, present);
                    }
                    if (status != V::Result::Ok) result = map_error(status);
                    else if (!present) result = 0;
                    else if (node.size > UINT32_MAX) result = -75;
                    else {
                        Q::FileEntry info = {};
                        for (unsigned i = 0; i + 1 < sizeof(info.name) && node.name[i]; ++i) info.name[i] = node.name[i];
                        info.size = static_cast<uint32_t>(node.size);
                        info.directory = node.directory ? 1u : 0u;
                        result = UserMemory::copy_to_user(current_running()->space, destination, &info, sizeof(info)) ? (listing ? 1 : 0) : UserABI::BadAddress;
                    }
                }
            }
#else
            // Standalone process probe retains its minimal embedded FS dependency.
            const FS::Entry* entry = FS::find(path);
            if (!entry) {
                result = Q::NotFound;
            } else if (call == UserABI::Call::FileRead) {
                if (entry->is_directory) result = Q::IsDirectory;
                else if (regs->rdx <= UINT32_MAX && regs->rdi > 0 && regs->rdi <= Q::ReadCapacity) {
                    FS::Handle handle = {entry, static_cast<uint32_t>(regs->rdx)};
                    uint8_t staging[Q::ReadCapacity] = {};
                    const uint32_t bytes = FS::read(&handle, staging, static_cast<uint32_t>(regs->rdi));
                    result = !bytes || UserMemory::copy_to_user(current_running()->space, regs->rsi, staging, bytes) ? static_cast<int32_t>(bytes) : UserABI::BadAddress;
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
                        result = UserMemory::copy_to_user(current_running()->space, destination, &info, sizeof(info)) ? (listing ? 1 : 0) : UserABI::BadAddress;
                    }
                }
            }
#endif
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
#if defined(YUANXIANGOS_SERVICE_MANAGER)
        case static_cast<uint32_t>(UserABI::Call::FileDescriptorOpen):
        case static_cast<uint32_t>(UserABI::Call::FileDescriptorRead):
        case static_cast<uint32_t>(UserABI::Call::FileDescriptorSeek):
        case static_cast<uint32_t>(UserABI::Call::FileDescriptorClose): {
            namespace F = UserABI::FileDescriptor;
            namespace V = YuanxiangOS::Vfs;
            static_assert(F::MaxFiles == V::MaxProcessFiles, "Descriptor capacity mismatch");
            const auto call = static_cast<UserABI::Call>(regs->rax);
            int32_t result = UserABI::InvalidArgument;
            auto& table = current_running()->descriptors;
            const auto map_error = [](V::Result status) -> int32_t {
                switch (status) {
                    case V::Result::Ok: return 0;
                    case V::Result::InvalidArgument: return UserABI::InvalidArgument;
                    case V::Result::InvalidHandle: return F::InvalidDescriptor;
                    case V::Result::NotFound: return F::NotFound;
                    case V::Result::IsDirectory: return F::IsDirectory;
                    case V::Result::NotDirectory: return -20;
                    case V::Result::CapacityExceeded: return F::SystemFileLimit;
                    case V::Result::Busy: return UserABI::WouldBlock;
                    case V::Result::ReadOnly: return -30;
                    case V::Result::Unsupported: return UserABI::NotImplemented;
                    case V::Result::DeviceFailed: return -19;
                    case V::Result::IoError: return F::IoError;
                }
                return F::IoError;
            };
            if (call == UserABI::Call::FileDescriptorOpen) {
                if (regs->rcx == F::PathCapacity && regs->rdx == F::ReadOnly && !regs->rsi && !regs->rdi) {
                    char path[F::PathCapacity]{};
                    if (!UserMemory::copy_from_user(current_running()->space, path, regs->rbx, sizeof(path))) {
                        result = UserABI::BadAddress;
                    } else {
                        uint32_t length = 0;
                        while (length < sizeof(path) && path[length]) ++length;
                        if (length && length < sizeof(path) && path[0] == '/') {
                            if (V::descriptor_count(table) >= V::MaxProcessFiles) result = F::TooManyFiles;
                            else {
                                V::Descriptor descriptor = V::InvalidDescriptor;
                                const auto status = V::open_descriptor(table, path, descriptor);
                                result = status == V::Result::Ok ? static_cast<int32_t>(descriptor) : map_error(status);
                            }
                        }
                    }
                }
            } else if (regs->rbx > 0x7fffffffULL || !regs->rbx) {
                result = F::InvalidDescriptor;
            } else if (!regs->rsi && !regs->rdi) {
                const auto descriptor = static_cast<V::Descriptor>(regs->rbx);
                if (call == UserABI::Call::FileDescriptorClose) {
                    if (!regs->rcx && !regs->rdx) result = map_error(V::close_descriptor(table, descriptor));
                } else if (call == UserABI::Call::FileDescriptorSeek) {
                    if (!regs->rdx) result = map_error(V::seek_descriptor(table, descriptor, regs->rcx));
                } else if (regs->rdx > 0 && regs->rdx <= F::ReadCapacity) {
                    uint8_t staging[F::ReadCapacity]{};
                    uint32_t transferred = 0;
                    const auto status = V::read_descriptor(table, descriptor, staging, static_cast<uint32_t>(regs->rdx), transferred);
                    if (status != V::Result::Ok) result = map_error(status);
                    else if (!transferred) result = 0;
                    else if (!UserMemory::copy_to_user(current_running()->space, regs->rcx, staging, transferred)) result = UserABI::BadAddress;
                    else {
                        // Commit the cursor only after the full userspace copy.
                        const auto committed = V::advance_descriptor(table, descriptor, transferred);
                        result = committed == V::Result::Ok ? static_cast<int32_t>(transferred) : map_error(committed);
                    }
                }
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::ServiceEnumerate): {
            namespace S = UserABI::Service;
            namespace M = Services::Manager;
            static_assert(S::Capacity == Services::MaxServices, "Service capacity mismatch");
            int32_t result = UserABI::PermissionDenied;
            if (Manager::has_capabilities(current_running()->info.pid, Capability::ServiceInspect)) {
                result = UserABI::InvalidArgument;
                if (regs->rbx <= UINT32_MAX && regs->rdx == sizeof(S::Entry) && !regs->rsi && !regs->rdi) {
                    Services::ServiceId id = 0;
                    const char* name = nullptr;
                    if (!M::ready()) {
                        result = UserABI::WouldBlock;
                    } else if (regs->rbx >= M::count()) {
                        result = 0;
                    } else if (M::enumerate(static_cast<uint32_t>(regs->rbx), id, name)) {
                        S::Entry entry = {};
                        entry.version = S::InterfaceVersion;
                        entry.id = id;
                        for (unsigned i = 0; i + 1 < sizeof(entry.name) && name[i]; ++i)
                            entry.name[i] = name[i];
                        result = UserMemory::copy_to_user(current_running()->space, regs->rcx, &entry, sizeof(entry)) ? 1 : UserABI::BadAddress;
                    }
                }
            }
            namespace A = Services::Audit;
            A::record(A::Origin::ServiceSyscall, A::Operation::Enumerate, current_running()->info.pid, regs->rbx, result);
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::ServiceInspect): {
            namespace S = UserABI::Service;
            namespace M = Services::Manager;
            int32_t result = UserABI::PermissionDenied;
            if (Manager::has_capabilities(current_running()->info.pid, Capability::ServiceInspect)) {
                result = UserABI::InvalidArgument;
                if (regs->rbx && regs->rbx <= UINT32_MAX && regs->rdx == sizeof(S::Status) && !regs->rsi && !regs->rdi) {
                    Services::ServiceStatus info = {};
                    if (!M::ready()) result = UserABI::WouldBlock;
                    else if (!M::inspect(static_cast<uint32_t>(regs->rbx), info)) result = S::NotFound;
                    else {
                        const S::Status status = {S::InterfaceVersion, static_cast<uint32_t>(regs->rbx),
                            static_cast<uint32_t>(info.state), info.configured ? 1u : 0u,
                            info.enabled ? 1u : 0u, info.pid, info.exit_code, 0u};
                        result = UserMemory::copy_to_user(current_running()->space, regs->rcx, &status, sizeof(status)) ? 0 : UserABI::BadAddress;
                    }
                }
            }
            namespace A = Services::Audit;
            A::record(A::Origin::ServiceSyscall, A::Operation::Inspect, current_running()->info.pid, regs->rbx, result);
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::ServiceControl): {
            namespace M = Services::Manager;
            int32_t result = UserABI::PermissionDenied;
            if (Manager::has_capabilities(current_running()->info.pid, Capability::ServiceControl)) {
                result = UserABI::InvalidArgument;
                if (regs->rbx && regs->rbx <= UINT32_MAX && regs->rcx <= 1u && !regs->rdx && !regs->rsi && !regs->rdi) {
                    if (!M::ready()) result = UserABI::WouldBlock;
                    else if (Manager::has_capabilities(current_running()->info.pid, Capability::RemoteManagement) &&
                             regs->rbx != M::HTTP) result = UserABI::PermissionDenied;
                    else result = M::request_enabled(static_cast<uint32_t>(regs->rbx), regs->rcx != 0) ? 0 : UserABI::InvalidArgument;
                }
            }
            namespace A = Services::Audit;
            A::record(A::Origin::ServiceSyscall, regs->rcx == 1u ? A::Operation::Enable : regs->rcx == 0u ? A::Operation::Disable : A::Operation::InvalidControl, current_running()->info.pid, regs->rbx, result);
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
#endif
#if defined(YUANXIANGOS_USE_LWIP)
        case static_cast<uint32_t>(UserABI::Call::SSHServiceStatus): {
            namespace S = YuanxiangOS::Net::SSHService;
            int32_t result = UserABI::PermissionDenied;
            if (Manager::has_capabilities(current_running()->info.pid, Capability::ServiceInspect)) {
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
                    result = UserMemory::copy_to_user(current_running()->space, regs->rbx, &status, sizeof(status)) ? 0 : UserABI::BadAddress;
                }
            }
            namespace A = Services::Audit;
            A::record(A::Origin::CompatibilitySyscall, A::Operation::Inspect, current_running()->info.pid, Services::Manager::SSH, result);
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::SSHServiceControl): {
            int32_t result = UserABI::PermissionDenied;
            if (Manager::has_capabilities(current_running()->info.pid, Capability::ServiceControl)) {
                if (regs->rbx > 1u || regs->rcx || regs->rdx || regs->rsi || regs->rdi) {
                    result = UserABI::InvalidArgument;
                } else {
                    result = Manager::has_capabilities(current_running()->info.pid, Capability::RemoteManagement)
                        ? UserABI::PermissionDenied
                        : (Services::Manager::request_enabled(Services::Manager::SSH, regs->rbx != 0) ? 0 : UserABI::InvalidArgument);
                }
            }
            namespace A = Services::Audit;
            A::record(A::Origin::CompatibilitySyscall, regs->rbx == 1u ? A::Operation::Enable : regs->rbx == 0u ? A::Operation::Disable : A::Operation::InvalidControl, current_running()->info.pid, Services::Manager::SSH, result);
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::LogQuery): {
            namespace L = UserABI::Log;
            int32_t result = UserABI::PermissionDenied;
            auto& slot = *current_running();
            if (Manager::has_capabilities(slot.info.pid, Capability::LogInspect)) {
                result = UserABI::InvalidArgument;
                if (regs->rbx && regs->rcx == sizeof(L::Request) && regs->rdx &&
                    regs->rsi == sizeof(L::Page) && !regs->rdi) {
                    L::Request request{};
                    L::Page page{};
                    if (!UserMemory::copy_from_user(slot.space, &request, regs->rbx, sizeof(request)))
                        result = UserABI::BadAddress;
                    else if (Services::Logging::query(request, page))
                        result = UserMemory::copy_to_user(slot.space, regs->rdx, &page, sizeof(page))
                            ? 0 : UserABI::BadAddress;
                }
            }
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::WebObserveTime): {
            int32_t result = UserABI::PermissionDenied;
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
            UserABI::WebManagement::TimeObservation observation{};
            result = UserABI::InvalidArgument;
            if (regs->rcx == sizeof(observation) && !regs->rdx && !regs->rsi && !regs->rdi) {
                if (!Services::WebDeployment::fixture_clock.observe(current_running()->info.pid, observation)) {
                    result = UserABI::PermissionDenied;
                } else {
                    result = UserMemory::copy_to_user(current_running()->space, regs->rbx,
                        &observation, sizeof(observation)) ? 0 : UserABI::BadAddress;
                }
            }
#endif
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::WebGetConfiguration): {
            int32_t result = UserABI::PermissionDenied;
#if defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
            // Serialized BSP syscall path. Never expose staging to another owner.
            static WebConfiguration::Configuration staging{};
            auto& config = Services::WebDeployment::configuration_slot;
            const uint32_t pid = current_running()->info.pid;
            result = UserABI::InvalidArgument;
            if (regs->rcx == sizeof(staging) && !regs->rdx && !regs->rsi && !regs->rdi) {
                if (!config.peek(pid, staging)) {
                    result = UserABI::PermissionDenied;
                } else if (!UserMemory::copy_to_user(current_running()->space, regs->rbx, &staging, sizeof(staging))) {
                    result = UserABI::BadAddress;
                } else {
                    result = config.consume(pid) ? 0 : UserABI::PermissionDenied;
                }
            }
            WebConfiguration::clear(staging);
#endif
            regs->rax = static_cast<uint64_t>(static_cast<int64_t>(result));
            return false;
        }
        case static_cast<uint32_t>(UserABI::Call::SSHGetConfiguration): {
            namespace C = YuanxiangOS::Net::SSHConfig;
            static_assert(sizeof(C::Configuration) == sizeof(UserABI::SSH::Configuration), "SSH configuration ABI mismatch");
            C::Configuration staging = {};
            const uint32_t pid = current_running()->info.pid;
            int32_t result = UserABI::InvalidArgument;
            if (regs->rcx == sizeof(staging)) {
                if (!C::peek(pid, staging)) {
                    result = UserABI::PermissionDenied;
                } else if (!UserMemory::copy_to_user(current_running()->space, regs->rbx, &staging, sizeof(staging))) {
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
                if (!yuanxiangos_random_bytes(random, bytes)) {
                    result = -5;
                } else if (!UserMemory::copy_to_user(current_running()->space, regs->rbx, random, bytes)) {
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
        namespace N = YuanxiangOS::UserABI::Network;
        constexpr uint32_t Allowed = N::Readable | N::Writable | N::Disconnected | N::Acceptable;
        constexpr uint32_t MaxWaitTicks = 60000;
        int32_t result = UserABI::InvalidArgument;
        if (regs->rbx && regs->rbx <= 0x7fffffffu && regs->rcx &&
            (regs->rcx & ~uint64_t(Allowed)) == 0 && regs->rdx <= MaxWaitTicks) {
            const uint32_t mask=static_cast<uint32_t>(regs->rcx);
            const uint32_t handle=static_cast<uint32_t>(regs->rbx);
            auto& slot=*current_running();
            result=socket_events(slot.info.pid,handle,mask);
            if (!result && regs->rdx) {
                auto* execution=current_execution();
                if (!execution || !interrupts_disabled() || slot.event_wait.sequence) invalid_process_return();
                if (!process_waits.arm(0,slot.info.pid,execution->ticket,socket_wait_key(handle),
                                       mask | N::Disconnected,Platform::Clock::ticks(),
                                       static_cast<uint32_t>(regs->rdx),slot.event_wait)) {
                    result=N::NoResources;
                } else {
                    result=socket_events(slot.info.pid,handle,mask);
                    if (!result) {
                        regs->rax=0;
                        stop(State::Blocked,StopReason::NetworkWait,*regs);
                        return true;
                    }
                    if (!process_waits.cancel_arm(0,slot.event_wait)) invalid_process_return();
                    slot.event_wait={};
                }
            }
        }
        regs->rax=static_cast<uint64_t>(static_cast<int64_t>(result));
        return false;
    }
        case static_cast<uint32_t>(UserABI::Call::SocketListen):
        case static_cast<uint32_t>(UserABI::Call::SocketAccept):
        case static_cast<uint32_t>(UserABI::Call::SocketOpen):
        case static_cast<uint32_t>(UserABI::Call::SocketConnect):
        case static_cast<uint32_t>(UserABI::Call::SocketEvents):
        case static_cast<uint32_t>(UserABI::Call::SocketRead):
        case static_cast<uint32_t>(UserABI::Call::SocketWrite):
        case static_cast<uint32_t>(UserABI::Call::SocketPeer):
        case static_cast<uint32_t>(UserABI::Call::SocketFinish):
        case static_cast<uint32_t>(UserABI::Call::SocketClose): {
            namespace S = YuanxiangOS::Net::Sockets;
            namespace N = YuanxiangOS::UserABI::Network;
            const auto call = static_cast<UserABI::Call>(regs->rax);
            const uint32_t owner = current_running()->info.pid;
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
                    case UserABI::Call::SocketPeer: {
                    if (regs->rdx != sizeof(N::Peer) || regs->rsi || regs->rdi) break;
                    N::Peer output{};
                    result = S::peer(owner, handle, output.address, output.port);
                    if (result == 0 && !UserMemory::copy_to_user(current_running()->space, regs->rcx, &output, sizeof(output)))
                        result = UserABI::BadAddress;
                    break;
                }
                case UserABI::Call::SocketFinish:
                        if (!regs->rcx && !regs->rdx && !regs->rsi && !regs->rdi)
                            result = S::finish(owner, handle);
                        break;
                    case UserABI::Call::SocketClose:
                        result = S::close(owner, handle);
                        break;
                    case UserABI::Call::SocketRead: {
                        if (!regs->rdx || regs->rdx > N::MaxTransfer) break;
                        result = S::peek(owner, handle, staging, static_cast<uint32_t>(regs->rdx));
                        if (result > 0) {
                            if (!UserMemory::copy_to_user(current_running()->space, regs->rcx, staging, static_cast<uint32_t>(result))) {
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
                        if (!UserMemory::copy_from_user(current_running()->space, staging, regs->rcx, bytes)) {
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
            const bool ok = UserMemory::copy_to_user(current_running()->space, regs->rbx, &status, sizeof(status));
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
    current_running()->info.fault_vector = regs->int_no;
    current_running()->info.fault_error = regs->err_code;
    if (regs->int_no == 14) {
        uintptr_t address;
        asm volatile("mov %%cr2, %0" : "=r"(address));
        current_running()->info.fault_address = address;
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
    if (!manager_cpu_authorized()) return false;
    if (!initialized || current_running()) return test_failure(260);
    const auto before = PhysicalMemory::stats();
    // push 42; xor eax,eax; int 80h; pop ebx; mov eax,1; int 80h
    static const uint8_t yield_exit[] = {
        0x6A,0x2A,0x31,0xC0,0xCD,0x80,0x5B,
        0xB8,0x01,0x00,0x00,0x00,0xCD,0x80
    };
    const uint32_t a = create_test_process(yield_exit, sizeof(yield_exit));
    if (!a) return test_failure(268);
    // Exercise supervisor capability ownership across actual CPL3 execution.
    if (has_capabilities(a, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (grant_capabilities(a, 0x80000000u)) return test_failure(__LINE__);
    if (grant_capabilities(0, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (!grant_capabilities(a, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (!has_capabilities(a, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (has_capabilities(a, Capability::ServiceControl)) return test_failure(__LINE__);
    if (grant_capabilities(a, Capability::ServiceControl)) return test_failure(__LINE__);
    ProcessInfo info = {};
    if (!dispatch_one() || !inspect(a, info) || info.reason != StopReason::Yield || info.state != State::Ready) return test_failure(270);
    if (!has_capabilities(a, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (!dispatch_one() || !inspect(a, info) || info.state != State::Exited || info.exit_code != 42) return test_failure(271);
    if (has_capabilities(a, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (find_quiescent_test_slot(a)->capabilities != Capability::None) return test_failure(__LINE__);
    if (grant_capabilities(a, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (!reap(a)) return test_failure(272);
    if (has_capabilities(a, Capability::ServiceInspect)) return test_failure(__LINE__);

    // Two independent processes use the same virtual stack addresses.
    static const uint8_t second_program[] = {
        0x6A,0x63,0x31,0xC0,0xCD,0x80,0x5B,
        0xB8,0x01,0x00,0x00,0x00,0xCD,0x80
    };
    const uint32_t p1 = create_test_process(yield_exit, sizeof(yield_exit));
    const uint32_t p2 = create_test_process(second_program, sizeof(second_program));
    if (!p1 || !p2) return test_failure(281);
    if (find_quiescent_test_slot(p1)->capabilities != Capability::None || find_quiescent_test_slot(p2)->capabilities != Capability::None)
        return test_failure(__LINE__);
    ProcessInfo i1 = {}, i2 = {};
    // The production FIFO queues p1 before p2 in creation order.
    // No direct manipulation of scheduler metadata is permitted.
    if (!dispatch_one() || !inspect(p1, i1) || i1.reason != StopReason::Yield) return test_failure(283);
    if (grant_capabilities(p1, Capability::ServiceInspect)) return test_failure(__LINE__);
    if (!dispatch_one() || !inspect(p2, i2) || i2.reason != StopReason::Yield) return test_failure(284);
    if (!dispatch_one() || !inspect(p1, i1) || i1.state != State::Exited || i1.exit_code != 42) return test_failure(285);
    if (!dispatch_one() || !inspect(p2, i2) || i2.state != State::Exited || i2.exit_code != 99) return test_failure(286);
    if (i1.dispatches != 2 || i2.dispatches != 2) return test_failure(287);
    if (!reap(p1) || !reap(p2)) return test_failure(288);
    YuanxiangOS::BootPresentation::checkpoint();

    // Deliberately non-cooperative user code: JMP $.
    // Only a hardware timer interrupt can return control to the kernel.
    static const uint8_t infinite_loop[] = {0xEB, 0xFE};
    const uint32_t busy = create_test_process(infinite_loop, sizeof(infinite_loop));
    const uint32_t cooperative = create_test_process(yield_exit, sizeof(yield_exit));
    if (!busy || !cooperative) return test_failure(295);
    // The production FIFO queues busy before cooperative.
    if (!dispatch_one() || !inspect(busy, info)) return test_failure(296);
    if (info.state != State::Ready || info.reason != StopReason::QuantumExpired ||
        info.cpu_ticks != DefaultQuantumTicks) return test_failure(298);
    YuanxiangOS::BootPresentation::checkpoint();
    if (!dispatch_one() || !inspect(cooperative, info) || info.reason != StopReason::Yield) return test_failure(299);
    if (!dispatch_one() || !inspect(busy, info)) return test_failure(300);
    if (info.reason != StopReason::QuantumExpired || info.dispatches != 2 ||
        info.cpu_ticks != 2 * DefaultQuantumTicks) return test_failure(302);
    YuanxiangOS::BootPresentation::checkpoint();
    if (!dispatch_one() || !inspect(cooperative, info) || info.state != State::Exited || info.exit_code != 42) return test_failure(303);
    if (!reap(cooperative)) return test_failure(304);
    // Test-only cancellation after returning to supervisor context.
    Slot* busy_slot = find_quiescent_test_slot(busy);
    if (!busy_slot || busy_slot->info.state != State::Ready) return test_failure(307);
    if (!terminate(busy, 0)) return test_failure(309);
    if (!reap(busy)) return test_failure(310);
    YuanxiangOS::BootPresentation::checkpoint();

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
    if (!c || !grant_capabilities(c, Capability::ServiceControl)) return test_failure(__LINE__);
    if (!dispatch_one() || !inspect(c, info)) return test_failure(323);
    if (info.state != State::Faulted || info.fault_vector != 13) return test_failure(324);
    if (has_capabilities(c, Capability::ServiceControl) || find_quiescent_test_slot(c)->capabilities != Capability::None)
        return test_failure(__LINE__);
    if (!reap(c)) return test_failure(324);
    YuanxiangOS::BootPresentation::checkpoint();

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
    YuanxiangOS::BootPresentation::checkpoint();

    // Exercise the actual BSP dispatcher with two independently authorized
    // Legacy contexts. The programs preserve XMM0 and x87 ST0 across yields.
    // mov ebx,imm32; movd xmm0,ebx; fld1; yield; movd ebx,xmm0;
    // store ST0 on the private user stack; verify 1.0f; exit with XMM0.
    static const uint8_t legacy_program[]={
        0xbb,0x00,0x00,0x00,0x00,
        0x66,0x0f,0x6e,0xc3,
        0xd9,0xe8,
        0x31,0xc0,0xcd,0x80,
        0x66,0x0f,0x7e,0xc3,
        0x48,0x83,0xec,0x08,
        0xd9,0x1c,0x24,
        0x81,0x3c,0x24,0x00,0x00,0x80,0x3f,
        0x75,0x07,
        0xb8,0x01,0x00,0x00,0x00,0xcd,0x80,
        0x0f,0x0b
    };
    namespace PF=X86::ProcessFpu64;
    namespace FF=X86::FpuContext64;
    if (PF::hardware_supported() && FF::supported_control_state(PF::read_cr4())) {
        const uint64_t original0=PF::read_cr0(), original4=PF::read_cr4();
        uint8_t code[sizeof(legacy_program)];
        for (unsigned i=0;i<sizeof(code);++i) code[i]=legacy_program[i];
        code[1]=17;
        const uint32_t fp1=create_test_process(code,sizeof(code));
        code[1]=93;
        const uint32_t fp2=create_test_process(code,sizeof(code));
        if (!fp1 || !fp2 || authorize_legacy_fpu(0) ||
            !authorize_legacy_fpu(fp1) || !authorize_legacy_fpu(fp2) ||
            authorize_legacy_fpu(fp1)) return test_failure(__LINE__);
        if (!dispatch_one() || !inspect(fp1,info) || info.reason!=StopReason::Yield ||
            authorize_legacy_fpu(fp1)) return test_failure(__LINE__);
        if (!dispatch_one() || !inspect(fp2,info) || info.reason!=StopReason::Yield)
            return test_failure(__LINE__);
        if (FF::read32(find_quiescent_test_slot(fp1)->floating_point.image,160)!=17 ||
            FF::read32(find_quiescent_test_slot(fp2)->floating_point.image,160)!=93 ||
            PF::read_cr0()!=original0 || PF::read_cr4()!=original4)
            return test_failure(__LINE__);
        if (!dispatch_one() || !inspect(fp1,info) || info.state!=State::Exited ||
            info.exit_code!=17 || !reap(fp1)) return test_failure(__LINE__);
        if (!dispatch_one() || !inspect(fp2,info) || info.state!=State::Exited ||
            info.exit_code!=93 || !reap(fp2)) return test_failure(__LINE__);
        // A recycled slot must neither inherit authority nor expose old data.
        const uint32_t fresh=create_test_process(forbidden_fpu,sizeof(forbidden_fpu));
        if (!fresh || find_quiescent_test_slot(fresh)->floating_point.authorized) return test_failure(__LINE__);
        for (unsigned i=32;i<416;++i)
            if (find_quiescent_test_slot(fresh)->floating_point.image.bytes[i]) return test_failure(__LINE__);
        if (!dispatch_one() || !inspect(fresh,info) || info.state!=State::Faulted ||
            info.fault_vector!=7 || !reap(fresh)) return test_failure(__LINE__);
        // A non-yielding SSE workload must survive repeated hardware preemption.
        static const uint8_t busy_sse[]={0x66,0x0f,0xef,0xc0,0x48,0xff,0xc0,0xeb,0xf7};
        const uint32_t fp_busy=create_test_process(busy_sse,sizeof(busy_sse));
        if (!fp_busy || !authorize_legacy_fpu(fp_busy)) return test_failure(__LINE__);
        uint64_t progress=0;
        for (unsigned n=0;n<3;++n) {
            if (!dispatch_one() || !inspect(fp_busy,info) || info.state!=State::Ready ||
                info.reason!=StopReason::QuantumExpired || info.dispatches!=n+1 ||
                info.cpu_ticks!=(n+1)*DefaultQuantumTicks ||
                find_quiescent_test_slot(fp_busy)->context.rax<=progress ||
                PF::read_cr0()!=original0 || PF::read_cr4()!=original4)
                return test_failure(__LINE__);
            progress=find_quiescent_test_slot(fp_busy)->context.rax;
            YuanxiangOS::BootPresentation::checkpoint();
        }
        if (!terminate(fp_busy,0) || !reap(fp_busy)) return test_failure(__LINE__);
        YuanxiangOS::BootPresentation::checkpoint();
        // An authorized task that faults must still restore the CPU environment.
        static const uint8_t fault_sse[]={0x66,0x0f,0xef,0xc0,0x0f,0x0b};
        const uint32_t fp_fault=create_test_process(fault_sse,sizeof(fault_sse));
        if (!fp_fault || !authorize_legacy_fpu(fp_fault) || !dispatch_one() ||
            !inspect(fp_fault,info) || info.state!=State::Faulted || info.fault_vector!=6 ||
            PF::read_cr0()!=original0 || PF::read_cr4()!=original4 || !reap(fp_fault))
            return test_failure(__LINE__);
        // Reject authority escalation even for a previously dispatched,
        // currently runnable integer-only process.
        const uint32_t late=create_test_process(yield_exit,sizeof(yield_exit));
        if (!late || !dispatch_one() || !inspect(late,info) ||
            info.state!=State::Ready || info.reason!=StopReason::Yield ||
            authorize_legacy_fpu(late) || find_quiescent_test_slot(late)->floating_point.authorized ||
            !dispatch_one() || !inspect(late,info) || info.state!=State::Exited ||
            info.exit_code!=42 || !reap(late)) return test_failure(__LINE__);
        const char marker[]="[PROC-FPU] LEGACY AUTHORIZATION ISOLATION PREEMPTION AND REAP PASS\r\n";
        for (unsigned i=0;marker[i];++i) {
            for (unsigned spin=0;spin<100000u;++spin) {
                if (inb(0x3FD)&0x20u) { outb(0x3F8,static_cast<uint8_t>(marker[i])); break; }
            }
        }
    }

    // Verify the scheduler can still execute a healthy process after both faults.
    const uint32_t healthy = create_test_process(yield_exit, sizeof(yield_exit));
    if (!healthy || !dispatch_one() || !dispatch_one() || !inspect(healthy, info)) return test_failure(359);
    if (info.state != State::Exited || info.exit_code != 42 || !reap(healthy)) return test_failure(360);

    // Supervisor termination must revoke authority even before reaping.
    const uint32_t terminated = create_test_process(yield_exit, sizeof(yield_exit));
    if (!terminated || !grant_capabilities(terminated, Capability::Known)) return test_failure(__LINE__);
    if (!terminate(terminated, 0) || has_capabilities(terminated, Capability::Known) ||
        find_quiescent_test_slot(terminated)->capabilities != Capability::None) return test_failure(__LINE__);
    if (!reap(terminated)) return test_failure(__LINE__);
    const uint32_t reused = create_test_process(yield_exit, sizeof(yield_exit));
    if (!reused || find_quiescent_test_slot(reused)->capabilities != Capability::None) return test_failure(__LINE__);
    if (!terminate(reused, 0) || !reap(reused)) return test_failure(__LINE__);
    YuanxiangOS::BootPresentation::checkpoint();

    // Exercise the full production process capacity and FIFO ordering.
    // No direct writes to scheduler internals or process states.
    uint32_t capacity_pids[MaxProcesses]{};
    Smp::TaskHandle capacity_handles[MaxProcesses]{};
    for (uint32_t i=0; i<MaxProcesses; ++i) {
        capacity_pids[i] = create_test_process(yield_exit, sizeof(yield_exit));
        if (!capacity_pids[i]) return test_failure(__LINE__);
        const auto* slot = find_quiescent_test_slot(capacity_pids[i]);
        Smp::TaskSnapshot snapshot{};
        if (!slot || !process_scheduler.inspect(slot->scheduler_task, snapshot) ||
            snapshot.state != Smp::TaskState::Ready || snapshot.cpu != 0 ||
            snapshot.affinity != 1u) return test_failure(__LINE__);
        capacity_handles[i] = slot->scheduler_task;
        YuanxiangOS::BootPresentation::checkpoint();
        if (process_scheduler.queued(0) != i+1) return test_failure(__LINE__);
    }
    if (create_test_process(yield_exit, sizeof(yield_exit)) ||
        process_scheduler.queued(0) != MaxProcesses) return test_failure(__LINE__);
    for (uint32_t round=0; round<2; ++round) {
        for (uint32_t i=0; i<MaxProcesses; ++i) {
            if (!dispatch_one() || !inspect(capacity_pids[i], info) ||
                info.dispatches != round+1 ||
                info.state != (round ? State::Exited : State::Ready) ||
                info.reason != (round ? StopReason::Exit : StopReason::Yield)) return test_failure(__LINE__);
            Smp::TaskSnapshot snapshot{};
            Smp::TaskHandle active{};
            if (!process_scheduler.inspect(capacity_handles[i], snapshot) ||
                snapshot.dispatch_generation != round+1 ||
                snapshot.state != (round ? Smp::TaskState::Terminal : Smp::TaskState::Ready) ||
                snapshot.cpu != (round ? Smp::NoCpu : 0u) ||
                process_scheduler.current(0, active) || current_running() ||
                !current_execution() || current_execution()->ticket.generation ||
                process_returns[0].active() ||
                VirtualMemory::active_directory() != VirtualMemory::kernel_directory()) return test_failure(__LINE__);
            if (round && info.exit_code != 42) return test_failure(__LINE__);
            YuanxiangOS::BootPresentation::checkpoint();
        }
    }
    if (process_scheduler.queued(0) || dispatch_one()) return test_failure(__LINE__);
    // Terminal but unreaped tasks still own their process and metadata slots.
    if (create_test_process(yield_exit, sizeof(yield_exit))) return test_failure(__LINE__);
    for (uint32_t i=0; i<MaxProcesses; ++i) {
        if (!reap(capacity_pids[i]) || inspect(capacity_pids[i], info)) return test_failure(__LINE__);
        Smp::TaskSnapshot snapshot{};
        if (process_scheduler.inspect(capacity_handles[i], snapshot) ||
            process_scheduler.terminate(capacity_handles[i])) return test_failure(__LINE__);
        YuanxiangOS::BootPresentation::checkpoint();
    }
    const uint32_t recycled = create_test_process(yield_exit, sizeof(yield_exit));
    const auto* recycled_slot = find_quiescent_test_slot(recycled);
    if (!recycled || !recycled_slot) return test_failure(__LINE__);
    for (const auto& handle : capacity_handles) {
        if (Smp::same_task(handle, recycled_slot->scheduler_task)) return test_failure(__LINE__);
    }
    if (!terminate(recycled, 17) || !inspect(recycled, info) ||
        info.state != State::Exited || info.exit_code != 17 || !reap(recycled) ||
        process_scheduler.queued(0) || dispatch_one()) return test_failure(__LINE__);
    // Both successful dispatch and empty-queue dispatch must leave the
    // production BSP without a stale execution lease.
    const auto authority_flags=X86::save_and_disable_interrupts();
    Smp::ExecutionAuthority::Snapshot authority_snapshot{};
    const bool authority_idle=process_authority.snapshot(authority_snapshot) &&
        authority_snapshot.authorized==1u && !authority_snapshot.active &&
        !authority_snapshot.draining && !authority_snapshot.uncertain;
    X86::restore_interrupts(authority_flags);
    if (!authority_idle) return test_failure(__LINE__);
    // Every retired process must release its permanent lifetime sidecar
    // without resetting its generation history.
    for (auto& lifetime:process_lifetimes) {
        const auto flags=X86::save_and_disable_interrupts();
        const auto snapshot=lifetime.snapshot();
        X86::restore_interrupts(flags);
        if (snapshot.phase!=Smp::ProcessLifetime::Phase::Empty ||
            snapshot.access!=Smp::ProcessLifetime::Access::None ||
            snapshot.cpu!=Smp::NoCpu || !snapshot.identity.generation) return test_failure(__LINE__);
    }
    const auto capacity_after = PhysicalMemory::stats();
    if (capacity_after.free_pages != before.free_pages ||
        capacity_after.allocated_pages != before.allocated_pages ||
        capacity_after.reserved_pages != before.reserved_pages ||
        capacity_after.total_pages != before.total_pages) return test_failure(__LINE__);
    const char scheduler_marker[] = "[PROC-SCHED] PRODUCTION FIFO CAPACITY GENERATION AND RETIREMENT PASS\r\n";
    for (unsigned i=0; scheduler_marker[i]; ++i) {
        for (unsigned spin=0; spin<100000u; ++spin) {
            if (inb(0x3FD) & 0x20u) {
                outb(0x3F8, static_cast<uint8_t>(scheduler_marker[i]));
                break;
            }
        }
    }

    const char capability_marker[] = "[CAPABILITY] PROCESS LIFECYCLE SELF TEST PASS\r\n";
    for (unsigned i = 0; capability_marker[i]; ++i) {
        for (unsigned spin = 0; spin < 100000u; ++spin) {
            if (inb(0x3FD) & 0x20u) {
                outb(0x3F8, static_cast<uint8_t>(capability_marker[i]));
                break;
            }
        }
    }
    const auto after = PhysicalMemory::stats();
    return before.free_pages == after.free_pages && before.allocated_pages == after.allocated_pages &&
           before.reserved_pages == after.reserved_pages &&
           VirtualMemory::active_directory() == VirtualMemory::kernel_directory() && !current_pid();
}

}
}

namespace YuanxiangOS {
namespace Process {
uint32_t Manager::ticks(){return Platform::Clock::ticks();}
}
}

#if defined(YUANXIANGOS_SMP_FIXTURE)
namespace YuanxiangOS::Process::RestrictedDispatch64 {
namespace H = Platform::SmpFixture::UserAcceptance;
namespace R = X86::SchedulerReturn64;
namespace U = X86::ApUserReturn64;
namespace C = X86::ApUserContext64;
namespace {
// Trusted bounded cooperative program. R12 survives every yield and
// migration. Final exit status proves all preceding iterations executed.
// A separate forbidden control call must return PermissionDenied.
constexpr uint8_t Program[] = {
    0xb8,0x04,0x00,0x00,0x00,0xcd,0x80,
    0x48,0x83,0xf8,0xf3,0x75,0x1d,
    0x45,0x31,0xe4,
    0x49,0xff,0xc4,0x31,0xc0,0xcd,0x80,
    0x41,0x81,0xfc,0x00,0x00,0x00,0x00,
    0x72,0xf0,
    0x44,0x89,0xe3,0xb8,0x01,0x00,0x00,0x00,0xcd,0x80,
    0x0f,0x0b
};
static_assert(sizeof(Program)==44);
static_assert(Program[23]==0x41 && Program[24]==0x81 && Program[25]==0xfc);
static_assert(Program[26]==0 && Program[27]==0 && Program[28]==0 && Program[29]==0);
static_assert(Program[30]==0x72 && Program[31]==0xf0);
static_assert(Program[42]==0x0f && Program[43]==0x0b);
static_assert(13+Program[12]==42, "Permission failure must branch to UD2");
static_assert(32+static_cast<int8_t>(Program[31])==16, "Iteration loop must return to INC R12");
struct alignas(64) RestrictedCpu {
    X86::ApUserIdt64 idt;
    X86::ApPreemptIdt64 preempt_idt;
    Platform::SmpFixture::LocalTimer timer;
    uint32_t preemptions=0;
    bool preempting=false;
    X86::ProcessFpu64::CpuSession floating_point;
    uint32_t fpu_restorations=0;
    ReturnSlots::Slot returned;
    R::StackRange scheduler_stack{};
    uintptr_t return_rsp=0;
    uint32_t apic_id=0;
    uint32_t dispatches=0;
    bool active=false;
    Smp::ExecutionAuthority::Lease execution_lease{};
};
RestrictedCpu restricted_cpus[Smp::CpuCapacity];
Smp::DispatchTicket restricted_ticket{};
Slot* restricted_task=nullptr;
Slot* restricted_preempt_task=nullptr;
uint32_t restricted_preempt_pid=0;
uint32_t restricted_preemptions=0;
uint32_t restricted_progress=0;
uint32_t restricted_arithmetic_samples=0;
X86::FpuContext64::Image restricted_fpu_initial;
X86::FpuContext64::Image restricted_fpu_expected;
uintptr_t restricted_apic_base=0;
Sync::AtomicU32 restricted_preempt_done;
Sync::AtomicU32 restricted_turn;
Sync::AtomicU32 restricted_done;
Sync::AtomicU32 restricted_failed;
Sync::AtomicU32 restricted_occupants;
uint32_t restricted_count=0;
uint32_t restricted_pid=0;
uint32_t restricted_yields=0;
uint32_t restricted_denials=0;
uintptr_t restricted_root=0;
Memory::PhysicalMemoryStats restricted_baseline{};
uint32_t restricted_pages=0;
Sync::AtomicU32 restricted_checkpoint;
// 0: waiting for real AP trap; 1: AP owns payload; 2: BSP verified registry.
Sync::AtomicU32 restricted_registry_gate;
constexpr uint32_t RegistryRounds=32;

// Separate concurrent acceptance phase. All mutable dispatch state is
// CPU-local; prepared identities remain immutable until BSP retirement.
using ProxyRequests=Smp::ServiceRequests;
// Request storage is shared with the guarded Manager retirement paths.
static_assert(ProxyRequests::MaxBytes==UserABI::MaxLogBytes);
uint32_t proxy_served[Smp::CpuCapacity]{};
Sync::AtomicU32 proxy_ready[Smp::CpuCapacity];
constexpr uint32_t ConcurrentRounds=32;
struct alignas(64) ConcurrentCpu {
    uint32_t pid=0;
    Smp::TaskHandle task{};
    Smp::DispatchTicket ticket{};
    Smp::ProcessLifetime::Lease payload{};
    Slot* running=nullptr;
    Smp::ServiceRequests::Ticket service_ticket{};
    uint32_t traps=0;
    uint32_t completed=0;
    bool active=false;
};
ConcurrentCpu concurrent_cpus[Smp::CpuCapacity];
constexpr uint32_t ConcurrentDispatches=ConcurrentRounds*2+1;
Sync::AtomicU32 concurrent_arrivals[ConcurrentDispatches];
Sync::AtomicU32 concurrent_departed;
// push rdi; xor r12d,r12d; inc r12; mov r13,[rsp]; xor eax,eax;
// int 80h; cmp r12d,32; jb loop; pop rbx; mov eax,1; int 80h; ud2.
// Each process receives a distinct token and stores it at the same
// virtual stack address. Every trap verifies the token and progress.
// Each iteration performs an actual LogWrite syscall, then verifies
// the returned byte count before advancing. The log buffer is the
// private stack token, containing four bytes specific to this process.
constexpr uint8_t ConcurrentProgram[]={
    0x57,0x45,0x31,0xe4,
    0x49,0xff,0xc4,0x4c,0x8b,0x2c,0x24,
    0x48,0x89,0xe3,
    0xb9,4,0,0,0,
    0xb8,4,0,0,0,0xcd,0x80,
    0x48,0x83,0xf8,4,0x75,0x12,
    0x31,0xc0,0xcd,0x80,
    0x41,0x83,0xfc,0x20,0x72,0xda,
    0x5b,0xb8,1,0,0,0,0xcd,0x80,0x0f,0x0b
};
static_assert(sizeof(ConcurrentProgram)==52);
static_assert(ConcurrentProgram[40]==0x72 && 42+static_cast<int8_t>(ConcurrentProgram[41])==4);
static_assert(ConcurrentProgram[30]==0x75 && 32+ConcurrentProgram[31]==50);
static_assert(ConcurrentProgram[50]==0x0f && ConcurrentProgram[51]==0x0b);
static_assert(ConcurrentRounds==32);
constexpr uint64_t concurrent_token(uint32_t id) noexcept {
    return 0x43505530u+id;
}
uint32_t concurrent_mask() noexcept {
    return ((1u<<restricted_count)-1u)&~1u;
}

bool fail() noexcept {
    restricted_failed.store_release(1);
    return false;
}
uint32_t next_cpu(uint32_t id) noexcept {
    return id+1==restricted_count ? 1 : id+1;
}
uint32_t iteration_count() noexcept {
    return (restricted_count-1)*Rounds;
}
bool owner(uint32_t id) noexcept {
    const auto identity=Platform::CpuLocal::current_identity();
    return id && id<restricted_count && identity.valid &&
           identity.id==restricted_cpus[id].apic_id && interrupts_disabled() &&
           !manager_cpu_authorized();
}
R::StackRange task_stack(const Slot& slot) noexcept {
    return {slot.kernel_stack,slot.kernel_stack+KernelStackPages*PageSize};
}
}

bool prepare(const Platform::CpuRuntime::Table& table,uintptr_t root) noexcept {
    if (restricted_count || !Manager::ready() || Manager::current_pid() ||
        !table.count() || table.count()>Smp::CpuCapacity ||
        VirtualMemory::active_directory()!=root || root!=VirtualMemory::kernel_directory()) return false;
    for (const auto& slot:slots)
        if (slot.info.pid || slot.space.directory || slot.kernel_stack ||
            slot.owned_count || slot.scheduler_task.generation) return false;
    restricted_count=table.count();
    restricted_root=root;
    if (restricted_count==1) {
        restricted_done.store_release(1);
        restricted_preempt_done.store_release(1);
        return true;
    }
    const auto* local=Platform::ApicProbe::local();
    if (!local || !local->hardware_enabled) return fail();
    restricted_apic_base=static_cast<uintptr_t>(local->physical_address);
    const auto mmio=VirtualMemory::translate(root,restricted_apic_base);
    if (!VirtualMemory::mmio_mapping(restricted_apic_base) || !mmio.present || mmio.user ||
        !mmio.writable || mmio.physical!=restricted_apic_base) return fail();
    for (uint32_t id=1;id<restricted_count;++id) {
        const auto* entry=table.get(id);
        auto& cpu=restricted_cpus[id];
        if (!entry || entry->logical_id!=id) return fail();
        cpu.apic_id=entry->apic_id;
        if (!cpu.idt.prepare(reinterpret_cast<uintptr_t>(&ap_terminal_exception64),
            reinterpret_cast<uintptr_t>(&ap_user_vector128),reinterpret_cast<uintptr_t>(&ap_user_vector6),
            reinterpret_cast<uintptr_t>(&ap_user_vector7),reinterpret_cast<uintptr_t>(&ap_user_vector13),
            reinterpret_cast<uintptr_t>(&ap_user_vector14))) return fail();
        if (!cpu.preempt_idt.prepare(reinterpret_cast<uintptr_t>(&ap_terminal_exception64),
            reinterpret_cast<uintptr_t>(&ap_user_vector226),
            reinterpret_cast<uintptr_t>(&ap_runtime_spurious_entry64))) return fail();
    }
    restricted_baseline=PhysicalMemory::stats();
    const uint32_t mask=(1u<<restricted_count)-1u;
    // Prepare authorization metadata only. AP execution remains denied
    // until the actual private CPU resources have been verified.
    const auto authority_flags=X86::save_and_disable_interrupts();
    const bool authority_prepared=process_authority.register_prepared(0,mask&~1u);
    X86::restore_interrupts(authority_flags);
    if (!authority_prepared || !process_scheduler.reconfigure_idle(1,mask)) return fail();
    uint8_t code[sizeof(Program)];
    for (uint32_t n=0;n<sizeof(code);++n) code[n]=Program[n];
    const uint32_t iterations=iteration_count();
    for (uint32_t n=0;n<4;++n) code[26+n]=static_cast<uint8_t>(iterations>>(n*8));
    restricted_pid=Manager::create_test_process(code,sizeof(code));
    restricted_task=find_quiescent_test_slot(restricted_pid);
    if (!restricted_task || restricted_task->capabilities!=Capability::None ||
        !process_scheduler.configure_initial_affinity(restricted_task->scheduler_task,mask) ||
        !process_scheduler.migrate(restricted_task->scheduler_task,1) ||
        !process_scheduler.configure_initial_affinity(restricted_task->scheduler_task,mask&~1u)) return fail();
    restricted_preempt_pid=Manager::create_test_process(RestrictedProgram64::Program,
                                                       sizeof(RestrictedProgram64::Program));
    restricted_preempt_task=find_quiescent_test_slot(restricted_preempt_pid);
    if (!restricted_preempt_task || restricted_preempt_task==restricted_task ||
        restricted_preempt_task->capabilities!=Capability::None ||
        !process_scheduler.configure_initial_affinity(restricted_preempt_task->scheduler_task,mask)) return fail();
    // Keep the second task queued on BSP until the cooperative task
    // has completely stopped. The BSP does not dispatch during this gate.
    restricted_preempt_task->context=RestrictedProgram64::initial(UserImageBase,UserStackTop-32);
    namespace F=X86::FpuContext64;
    if (!F::initialize(restricted_fpu_initial,X86::ProcessFpu64::TrustedMask)) return fail();
    Platform::SmpFixture::FpuAcceptance::pattern(restricted_fpu_initial,0,197);
    restricted_fpu_initial.bytes[1]=0x07;
    F::write32(restricted_fpu_initial,24,F::DefaultMxcsr|0x2000);
    restricted_preempt_task->floating_point.image=restricted_fpu_initial;
    if (!restricted_preempt_task->floating_point.authorize(restricted_preempt_task->info.dispatches)) return fail();
    // Prepare independent processes on BSP, but keep their queues on BSP
    // until both existing serial acceptance tasks have stopped.
    for (uint32_t id=1;id<restricted_count;++id) {
        auto& local=concurrent_cpus[id];
        local.pid=Manager::create_test_process(ConcurrentProgram,sizeof(ConcurrentProgram));
        auto* slot=find_quiescent_test_slot(local.pid);
        if (!slot || slot->capabilities!=Capability::None) return fail();
        local.task=slot->scheduler_task;
        slot->context.rflags=2;
        slot->context.rdi=concurrent_token(id);
        if (!process_scheduler.configure_initial_affinity(local.task,1u|(1u<<id))) return fail();
    }
    const auto prepared=PhysicalMemory::stats();
    if (prepared.allocated_pages<=restricted_baseline.allocated_pages ||
        prepared.free_pages>=restricted_baseline.free_pages ||
        prepared.total_pages!=restricted_baseline.total_pages ||
        prepared.reserved_pages!=restricted_baseline.reserved_pages) return fail();
    restricted_pages=prepared.allocated_pages-restricted_baseline.allocated_pages;
    if (restricted_baseline.free_pages-prepared.free_pages!=restricted_pages) return fail();
    restricted_task->context.rflags=2;
    restricted_checkpoint.store_release(1);
    restricted_turn.store_release(1);
    return true;
}

bool authorize_arrived(uint32_t confirmed_mask) noexcept {
    if (!Manager::ready() || Manager::current_pid() || !restricted_count ||
        restricted_failed.load_acquire() ||
        VirtualMemory::active_directory()!=restricted_root) return false;
    const uint32_t expected=(1u<<restricted_count)-1u;
    if (confirmed_mask!=expected) return false;
    const auto flags=X86::save_and_disable_interrupts();
    Smp::ExecutionAuthority::Snapshot snapshot{};
    const bool valid=process_authority.snapshot(snapshot) &&
        snapshot.prepared==expected && snapshot.authorized==1u &&
        !snapshot.active && !snapshot.draining && !snapshot.uncertain;
    const bool granted=valid && (expected==1u ||
        process_authority.grant(0,expected&~1u,confirmed_mask));
    X86::restore_interrupts(flags);
    return granted;
}

static bool service_proxy_request(const ProxyRequests::Request& request) noexcept {
    const uint32_t id=request.source;
    if (!manager_cpu_authorized() || Manager::current_pid() ||
        VirtualMemory::active_directory()!=restricted_root ||
        !id || id>=restricted_count || request.operation!=ProxyRequests::Operation::LogWrite ||
        request.bytes!=4 || request.pid!=concurrent_cpus[id].pid ||
        !Smp::same_task(request.ticket.task,concurrent_cpus[id].task) ||
        !Smp::same_task(request.dispatch.task,request.ticket.task) ||
        !Smp::same_task(request.wait.task,request.ticket.task) || request.dispatch.cpu!=id ||
        proxy_served[id]>=ConcurrentRounds || request.wait.generation!=proxy_served[id]+1 ||
        request.dispatch.generation!=uint64_t(proxy_served[id])*2+1) return fail();
    const auto token=concurrent_token(id);
    for (uint32_t n=0;n<request.bytes;++n) {
        if (request.data[n]!=static_cast<uint8_t>(token>>(n*8))) return fail();
    }
    // Local IRQ exclusion protects the BSP's metadata and service paths.
    // No queue or scheduler spinlock is held across the actual log write.
    const auto flags=X86::save_and_disable_interrupts();
    bool ok=false;
    {
        ManagementLease access(request.pid);
        auto* slot=access.get();
        Smp::TaskSnapshot snapshot{};
        Smp::ExecutionAuthority::Snapshot authority{};
        if (access && slot->info.state==State::Blocked &&
            proxy_requests.occupied(request.ticket.task) &&
            slot->info.reason==StopReason::ServiceProxy && slot->capabilities==Capability::None &&
            Smp::same_task(slot->scheduler_task,request.ticket.task) &&
            Smp::same_task(slot->scheduler_wait.task,request.wait.task) &&
            slot->scheduler_wait.generation==request.wait.generation &&
            process_scheduler.inspect(request.ticket.task,snapshot) &&
            snapshot.state==Smp::TaskState::Blocked && snapshot.cpu==Smp::NoCpu &&
            snapshot.wait_generation==request.wait.generation &&
            snapshot.dispatch_generation==request.dispatch.generation &&
            process_authority.snapshot(authority) &&
            !(authority.active&(1u<<id)) && !(authority.uncertain&(1u<<id))) {
#if defined(YUANXIANGOS_SERVICE_MANAGER)
            const int32_t result=static_cast<int32_t>(Services::Logging::write_user(
                reinterpret_cast<const char*>(request.data),request.bytes));
            ProxyRequests::Request confirmed{};
            int32_t actual=0;
            if (proxy_requests.complete(0,request.ticket,result) &&
                proxy_requests.completed(0,request.ticket,confirmed,actual) && actual==result) {
                // Preserve the real service result, including partial writes.
                // AP dispatch is held by proxy_ready until this lease is released.
                ok=process_scheduler.wake_commit(request.wait,id,
                    [&]() noexcept {
                        slot->context.rax=static_cast<uint64_t>(static_cast<int64_t>(actual));
                        slot->scheduler_wait={};
                        slot->info.state=State::Ready;
                        slot->info.reason=StopReason::None;
                    });
                if (ok) ok=proxy_requests.retire(0,request.ticket,true);
            }
#endif
        }
    }
    X86::restore_interrupts(flags);
    if (!ok) return fail();
    ++proxy_served[id];
    // Publish only after all BSP payload access and lease release.
    proxy_ready[id].store_release(proxy_served[id]);
    return true;
}

static bool exercise_proxy_bsp() noexcept {
    uint32_t idle=0;
    while (concurrent_departed.load_acquire()!=concurrent_mask()) {
        if (restricted_failed.load_acquire()) return false;
        ProxyRequests::Request request{};
        const auto flags=X86::save_and_disable_interrupts();
        const bool claimed=proxy_requests.claim(0,request);
        X86::restore_interrupts(flags);
        if (claimed) {
            // A Serving request must retain the process generation even
            // after the AP has released its hardware execution ownership.
            if (Manager::terminate(request.pid,0) || Manager::reap(request.pid)) return fail();
            if (!service_proxy_request(request)) return false;
            idle=0;
        } else {
            if (++idle>=PollLimit) return fail();
            Sync::cpu_relax();
        }
    }
    for (uint32_t id=1;id<restricted_count;++id) {
        const auto flags=X86::save_and_disable_interrupts();
        const bool occupied=proxy_requests.occupied(concurrent_cpus[id].task);
        X86::restore_interrupts(flags);
        if (occupied || proxy_served[id]!=ConcurrentRounds ||
            proxy_ready[id].load_acquire()!=ConcurrentRounds) return fail();
    }
    return !restricted_failed.load_acquire();
}
bool exercise_registry_concurrent() noexcept {
    if (!Manager::ready() || Manager::current_pid() || !restricted_count ||
        VirtualMemory::active_directory()!=restricted_root) return fail();
    if (restricted_count==1) return restricted_registry_gate.load_acquire()==0;
    for (uint32_t spin=0;restricted_registry_gate.load_acquire()!=1;++spin) {
        if (spin==PollLimit || restricted_failed.load_acquire()) return fail();
        Sync::cpu_relax();
    }
    // Obtain the running handle from scheduler metadata, never by
    // reading the AP-owned mutable process payload.
    Smp::TaskHandle running{};
    Smp::TaskSnapshot snapshot{};
    ProcessInfo info{};
    if (!process_scheduler.current(1,running) ||
        !process_scheduler.inspect(running,snapshot) ||
        snapshot.state!=Smp::TaskState::Running || snapshot.cpu!=1 ||
        process_registry.count()!=restricted_count+1) return fail();
    uint32_t previous_pid=0;
    uint32_t previous_index=UINT32_MAX;
    Smp::TaskHandle previous_task{};
    static const uint8_t code[]={0x31,0xDB,0xB8,1,0,0,0,0xCD,0x80};
    for (uint32_t round=0;round<RegistryRounds;++round) {
        if (restricted_failed.load_acquire() || restricted_registry_gate.load_acquire()!=1 ||
            restricted_occupants.load_acquire()!=1 ||
            Manager::inspect(restricted_pid,info) ||
            Manager::terminate(restricted_pid,0) || Manager::reap(restricted_pid)) return fail();
        const uint32_t pid=Manager::create_test_process(code,sizeof(code));
        if (!pid || pid<=previous_pid || pid==restricted_pid || pid==restricted_preempt_pid ||
            process_registry.count()!=restricted_count+2 || !Manager::inspect(pid,info) ||
            info.pid!=pid || info.state!=State::Ready || info.dispatches) return fail();
        Smp::ProcessRegistry::Reference reference{};
        const auto flags=X86::save_and_disable_interrupts();
        const bool acquired=process_registry.acquire_pid(0,pid,reference);
        const bool released=acquired && process_registry.release(0,reference);
        X86::restore_interrupts(flags);
        if (!released || reference.pid!=pid) return fail();
        const auto handle=reference.task;
        if (!process_scheduler.inspect(handle,snapshot) ||
            snapshot.state!=Smp::TaskState::Ready || snapshot.cpu!=0) return fail();
        if (round && (reference.index!=previous_index || handle.slot!=previous_task.slot ||
            handle.generation<=previous_task.generation ||
            Manager::inspect(previous_pid,info) || Manager::terminate(previous_pid,0) ||
            Manager::reap(previous_pid) || process_scheduler.inspect(previous_task,snapshot))) return fail();
        if (!Manager::terminate(pid,round+1) || !Manager::inspect(pid,info) ||
            info.state!=State::Exited || info.exit_code!=round+1 ||
            !process_scheduler.inspect(handle,snapshot) ||
            snapshot.state!=Smp::TaskState::Terminal || snapshot.cpu!=Smp::NoCpu ||
            !Manager::reap(pid) || Manager::inspect(pid,info) ||
            process_scheduler.inspect(handle,snapshot) || process_registry.count()!=restricted_count+1) return fail();
        previous_pid=pid;
        previous_index=reference.index;
        previous_task=handle;
        if (!process_scheduler.inspect(running,snapshot) ||
            snapshot.state!=Smp::TaskState::Running || snapshot.cpu!=1) return fail();
    }
    if (restricted_failed.load_acquire()) return false;
    restricted_registry_gate.store_release(2);
    return exercise_proxy_bsp();
}

static uintptr_t concurrent_dispatch(uint32_t id,const X86::InterruptFrame64* frame) noexcept {
    auto& local=concurrent_cpus[id];
    auto& cpu=restricted_cpus[id];
    auto* slot=local.running;
    if (!local.active || !frame || !slot || local.ticket.cpu!=id ||
        !Smp::same_task(local.ticket.task,local.task) ||
        !Smp::same_task(slot->scheduler_task,local.task) ||
        slot->info.state!=State::Running || VirtualMemory::active_directory()!=slot->space.directory ||
        !U::valid_trap_frame(task_stack(*slot),reinterpret_cast<uintptr_t>(frame)) ||
        !U::valid_return_stack(cpu.scheduler_stack,cpu.return_rsp)) return 0;
    UserContext saved{};
    if (!C::capture(*frame,saved,UserImageBase,UserImageBase+sizeof(ConcurrentProgram),
        UserStackTop-UserStackPages*PageSize,UserStackTop)) return 0;
    const uint32_t round=local.traps;
    if (round>=ConcurrentDispatches || saved.r13!=concurrent_token(id) ||
        local.service_ticket.sequence) return 0;
    const bool terminal=round==ConcurrentDispatches-1;
    const bool service=!terminal && !(round&1u);
    if (terminal) {
        if (saved.rax!=1 || saved.rbx!=concurrent_token(id) ||
            saved.r12!=ConcurrentRounds || saved.rsp!=UserStackTop) return 0;
    } else {
        if (saved.r12!=round/2+1 || saved.rsp!=UserStackTop-8) return 0;
        if (service) {
            uint8_t data[4]{};
            if (saved.rax!=4 || saved.rcx!=sizeof(data) || saved.rbx!=saved.rsp ||
                !UserMemory::copy_from_user(slot->space,data,saved.rbx,sizeof(data))) return 0;
            const auto token=concurrent_token(id);
            for (uint32_t n=0;n<sizeof(data);++n) {
                if (data[n]!=static_cast<uint8_t>(token>>(n*8))) return 0;
            }
            if (!proxy_requests.reserve(id,slot->info.pid,local.ticket,
                ProxyRequests::Operation::LogWrite,data,sizeof(data),local.service_ticket)) return 0;
        } else if (saved.rax) return 0;
    }
    // No participant may publish Stopping before every AP has arrived
    // in a validated real CPL3 trap with an independently owned task.
    const uint32_t bit=1u<<id;
    if (concurrent_arrivals[round].fetch_or_acq_rel(bit)&bit) return 0;
    for (uint32_t spin=0;concurrent_arrivals[round].load_acquire()!=concurrent_mask();++spin) {
        if (spin==PollLimit || restricted_failed.load_acquire()) return 0;
        Sync::cpu_relax();
    }
    if (!process_scheduler.begin_stop(local.ticket,terminal ? Smp::StopAction::Terminal :
        service ? Smp::StopAction::Blocked : Smp::StopAction::Ready)) return 0;
    slot->context=saved;
    slot->info.state=terminal ? State::Exited : service ? State::Blocked : State::Ready;
    slot->info.reason=terminal ? StopReason::Exit : service ? StopReason::ServiceProxy : StopReason::Yield;
    if (terminal) slot->info.exit_code=static_cast<uint32_t>(saved.rbx);
    uintptr_t destination=0;
    if (!cpu.returned.arm(cpu.apic_id,slot->space.directory,task_stack(*slot),cpu.return_rsp,true) ||
        !cpu.returned.consume(cpu.apic_id,slot->space.directory,reinterpret_cast<uintptr_t>(frame),
            sizeof(*frame),true,destination)) return 0;
    ++local.traps;
    local.active=false;
    cpu.active=false;
    return destination;
}

bool active(uint32_t id) noexcept {
    return owner(id) && restricted_cpus[id].active &&
        process_authority.validate(id,restricted_cpus[id].execution_lease);
}

uintptr_t dispatch(uint32_t id,const X86::InterruptFrame64* frame) noexcept {
    if (active(id) && concurrent_cpus[id].active) {
        const auto result=concurrent_dispatch(id,frame);
        if (!result) fail();
        return result;
    }
    if (!active(id) || !frame || restricted_turn.load_acquire()!=id ||
        restricted_occupants.load_acquire()!=1 || restricted_ticket.cpu!=id) return 0;
    auto& cpu=restricted_cpus[id];
    auto* selected=cpu.preempting ? restricted_preempt_task : restricted_task;
    if (!selected || !Smp::same_task(restricted_ticket.task,selected->scheduler_task) ||
        selected->info.state!=State::Running ||
        VirtualMemory::active_directory()!=selected->space.directory) return 0;
    restricted_checkpoint.store_release(4);
    auto& slot=*selected;
    if (!U::valid_trap_frame(task_stack(slot),reinterpret_cast<uintptr_t>(frame)) ||
        !U::valid_return_stack(cpu.scheduler_stack,cpu.return_rsp)) return 0;
    UserContext saved{};
    if (cpu.preempting) {
        if (!RestrictedProgram64::capture(*frame,slot.context,UserImageBase,
            UserStackTop-UserStackPages*PageSize,UserStackTop,saved) ||
            restricted_preemptions>=iteration_count() || !cpu.timer.acknowledge()) return 0;
        if (!cpu.floating_point.active() || !cpu.floating_point.leave(slot.floating_point)) return 0;
        const bool before_xor=saved.rip==UserImageBase+RestrictedProgram64::AfterInc;
        if (!X86::ApFpuPreemptState64::expected(restricted_fpu_initial,saved.rax,before_xor,
                X86::ProcessFpu64::TrustedMask,restricted_fpu_expected) ||
            !X86::ProcessFpu64::CpuSession::equal_state(slot.floating_point.image,restricted_fpu_expected)) return 0;
        const uint64_t arithmetic=saved.rax-(before_xor ? 1u : 0u);
        const bool previous_before_xor=slot.context.rip==UserImageBase+RestrictedProgram64::AfterInc;
        const uint64_t previous=slot.context.rax-(previous_before_xor ? 1u : 0u);
        if (arithmetic<previous) return 0;
        if (arithmetic>previous) ++restricted_arithmetic_samples;
        ++cpu.fpu_restorations;
        if (saved.rax>slot.context.rax) ++restricted_progress;
        ++restricted_preemptions;
        ++slot.info.cpu_ticks;
        const bool terminal=restricted_preemptions==iteration_count();
        if (!process_scheduler.begin_stop(restricted_ticket,terminal ?
            Smp::StopAction::Terminal : Smp::StopAction::Ready) ||
            process_scheduler.migrate(slot.scheduler_task,next_cpu(id))) return 0;
        slot.context=saved;
        slot.info.state=terminal ? State::Exited : State::Ready;
        slot.info.reason=StopReason::QuantumExpired;
        if (terminal) slot.info.exit_code=restricted_preemptions;
        uintptr_t destination=0;
        if (!cpu.returned.arm(cpu.apic_id,slot.space.directory,task_stack(slot),cpu.return_rsp,true) ||
            !cpu.returned.consume(cpu.apic_id,slot.space.directory,reinterpret_cast<uintptr_t>(frame),
                                sizeof(*frame),true,destination)) return 0;
        cpu.active=false;
        restricted_checkpoint.store_release(5);
        return destination;
    }
    if (!C::capture(*frame,saved,UserImageBase,UserImageBase+sizeof(Program),
        UserStackTop-UserStackPages*PageSize,UserStackTop)) return 0;
    State state=State::Ready;
    StopReason reason=StopReason::Yield;
    if (saved.rax==4 && !restricted_denials && !restricted_yields) {
        // The actual CPL3 trap, private CR3 and execution lease have
        // already been validated. Keep payload ownership throughout
        // the BSP registry acceptance, without holding a spinlock.
        if (id!=1 || restricted_registry_gate.exchange_acq_rel(1)!=0) {
            fail();
            return 0;
        }
        for (uint32_t spin=0;restricted_registry_gate.load_acquire()!=2;++spin) {
            if (spin==PollLimit || restricted_failed.load_acquire()) {
                fail();
                return 0;
            }
            Sync::cpu_relax();
        }
        saved.rax=static_cast<uint64_t>(static_cast<int64_t>(UserABI::PermissionDenied));
        ++restricted_denials;
    } else if (saved.rax==0 && restricted_denials==1 && restricted_yields<iteration_count() &&
               saved.r12==uint64_t(restricted_yields)+1) {
        saved.rax=0;
        ++restricted_yields;
    } else if (saved.rax==1 && restricted_yields==iteration_count() && saved.rbx==iteration_count()) {
        state=State::Exited;
        reason=StopReason::Exit;
        slot.info.exit_code=static_cast<uint32_t>(saved.rbx);
    } else return 0;
    if (!process_scheduler.begin_stop(restricted_ticket,state==State::Exited ?
        Smp::StopAction::Terminal : Smp::StopAction::Ready)) return 0;
    if (process_scheduler.migrate(slot.scheduler_task,next_cpu(id))) return 0;
    slot.context=saved;
    slot.info.state=state;
    slot.info.reason=reason;
    // No shared TTY, VFS, GUI, network, clock or logging operation here.
    // BSP retains all service teardown and resource retirement authority.
    uintptr_t destination=0;
    if (!cpu.returned.arm(cpu.apic_id,slot.space.directory,task_stack(slot),cpu.return_rsp,true) ||
        !cpu.returned.consume(cpu.apic_id,slot.space.directory,reinterpret_cast<uintptr_t>(frame),
                            sizeof(*frame),true,destination)) return 0;
    cpu.active=false;
    restricted_checkpoint.store_release(5);
    return destination;
}
}
#endif

#if defined(YUANXIANGOS_SMP_FIXTURE)
namespace YuanxiangOS::Process::RestrictedDispatch64 {

static bool execute_concurrent(uint32_t id,Platform::CpuRuntime::PrivateResources& resource) noexcept {
    auto& cpu=restricted_cpus[id];
    auto& local=concurrent_cpus[id];
    if (!owner(id) || !local.pid || !local.task.generation || cpu.active ||
        cpu.execution_lease.generation || cpu.returned.active() || local.running ||
        !restricted_preempt_done.load_acquire()) return fail();
    for (uint32_t round=0;round<ConcurrentDispatches;++round) {
        if (restricted_failed.load_acquire() || local.completed!=round || local.traps!=round ||
            cpu.active || local.active || local.running || local.ticket.generation ||
            local.payload.sequence || cpu.execution_lease.generation) return fail();
        if (!process_authority.claim(id,cpu.execution_lease) ||
            !process_scheduler.claim_if(id,local.ticket,PayloadClaim{id,local.running,local.payload}) ||
            !local.running || !Smp::same_task(local.ticket.task,local.task)) return fail();
        // Mutable payload access begins only after the combined claim.
        auto& slot=*local.running;
        const auto trap=task_stack(slot);
        if (slot.info.pid!=local.pid || slot.info.state!=State::Ready ||
            slot.capabilities!=Capability::None || !R::valid_stack(trap) ||
            !R::disjoint(trap,cpu.scheduler_stack) ||
            !C::valid(slot.context,UserImageBase,UserImageBase+sizeof(ConcurrentProgram),
                UserStackTop-UserStackPages*PageSize,UserStackTop)) return fail();
        X86::DescriptorTablePointer64 old_idt{},observed_idt{};
        asm volatile("sidt %0" : "=m"(old_idt));
        const auto old_rsp0=resource.descriptors().tss().rsp0;
        if (old_rsp0!=resource.kernel_stack_top() ||
            !resource.set_active_kernel_stack(old_rsp0,trap.top)) return fail();
        asm volatile("lidt %0" :: "m"(cpu.idt.pointer()) : "memory");
        uint64_t old_cr0=0;
        asm volatile("mov %%cr0, %0" : "=r"(old_cr0));
        const auto old_cr4=X86::ProcessFpu64::read_cr4();
        if (!VirtualMemory::activate(slot.space)) return fail();
        const auto restricted_cr0=old_cr0|(1ULL<<3);
        asm volatile("mov %0, %%cr0" :: "r"(restricted_cr0) : "memory");
        slot.info.state=State::Running;
        slot.info.reason=StopReason::None;
        ++slot.info.dispatches;
        cpu.return_rsp=0;
        local.active=true;
        cpu.active=true;
        uintptr_t before=0,after=0;
        asm volatile("mov %%rsp, %0" : "=r"(before) :: "memory");
        ap_enter_user64(&slot.context,&cpu.return_rsp);
        asm volatile("mov %%rsp, %0" : "=r"(after) :: "memory");
        if (cpu.active || local.active || local.traps!=round+1 || before!=after ||
            !owner(id) || VirtualMemory::active_directory()!=slot.space.directory ||
            !cpu.returned.finish(cpu.apic_id,after,true)) return fail();
        VirtualMemory::activate_kernel();
        asm volatile("mov %0, %%cr0" :: "r"(old_cr0) : "memory");
        asm volatile("lidt %0" :: "m"(old_idt) : "memory");
        if (!resource.set_active_kernel_stack(trap.top,old_rsp0)) return fail();
        asm volatile("sidt %0" : "=m"(observed_idt));
        uint64_t observed_cr0=0;
        asm volatile("mov %%cr0, %0" : "=r"(observed_cr0));
        Smp::TaskSnapshot snapshot{};
        if (!owner(id) || VirtualMemory::active_directory()!=restricted_root ||
            observed_cr0!=old_cr0 || X86::ProcessFpu64::read_cr4()!=old_cr4 ||
            observed_idt.base!=old_idt.base || observed_idt.limit!=old_idt.limit ||
            resource.descriptors().tss().rsp0!=old_rsp0 ||
            !process_scheduler.inspect(local.task,snapshot) ||
            snapshot.state!=Smp::TaskState::Stopping || snapshot.cpu!=id) return fail();
        const auto ticket=local.ticket;
        const bool service=local.service_ticket.sequence!=0;
        const bool expected_service=round<ConcurrentDispatches-1 && !(round&1u);
        if (service!=expected_service || (slot.info.state==State::Blocked)!=service) return fail();
        Smp::WaitTicket wait{};
        auto& lifetime=lifetime_of(slot);
        if (!process_scheduler.complete_stop_commit(ticket,wait,
            [&](const Smp::WaitTicket& prepared) noexcept {
                if (bool(prepared.generation)!=service) invalid_process_return();
                slot.scheduler_wait=prepared;
                local.running=nullptr;
                local.ticket={};
                cpu.return_rsp=0;
                if (!lifetime.release(id,local.payload)) invalid_process_return();
                local.payload={};
            }) || bool(wait.generation)!=service) return fail();
        Smp::WaitTicket duplicate{};
        if (process_scheduler.complete_stop(ticket,duplicate)) return fail();
        // No process payload access after the lease release above.
        if (!process_authority.depart(id,cpu.execution_lease)) return fail();
        cpu.execution_lease={};
        // Publish only after CR3, return stack, descriptors, execution
        // authority and payload ownership have all been released.
        if (service) {
            const uint32_t expected=round/2+1;
            if (!proxy_requests.publish(id,local.service_ticket,wait,true)) return fail();
            for (uint32_t spin=0;proxy_ready[id].load_acquire()!=expected;++spin) {
                if (spin==PollLimit || restricted_failed.load_acquire()) return fail();
                Sync::cpu_relax();
            }
            if (proxy_requests.occupied(local.task)) return fail();
            local.service_ticket={};
        }
        ++local.completed;
    }
    if (concurrent_departed.fetch_or_acq_rel(1u<<id)&(1u<<id)) return fail();
    return true;
}

bool execute(uint32_t id,R::StackRange scheduler_stack,
             Platform::CpuRuntime::PrivateResources& resource) noexcept {
    if (!owner(id) || resource.state()!=Platform::CpuRuntime::ResourceState::Published ||
        resource.logical_id()!=id ||
        resource.apic_id()!=restricted_cpus[id].apic_id ||
        VirtualMemory::active_directory()!=restricted_root ||
        !R::valid_stack(scheduler_stack) || !restricted_task) return fail();
    auto& cpu=restricted_cpus[id];
    cpu.scheduler_stack=scheduler_stack;
    if (!cpu.returned.prepare(cpu.apic_id,scheduler_stack)) return fail();
    uint32_t polls=0;
    // Sequential cooperative and preemptible tasks share the same real
    // scheduler and hardware return lifecycle, but never the same IDT.
    while (!restricted_preempt_done.load_acquire()) {
        if (restricted_failed.load_acquire()) return false;
        if (restricted_turn.load_acquire()!=id) {
            if (++polls>=PollLimit) return fail();
            Sync::cpu_relax();
            continue;
        }
        polls=0;
        if (restricted_preempt_done.load_acquire()) break;
        const bool preempt=restricted_done.load_acquire()!=0;
        // The cooperative-to-preemptible transition publishes a new
        // owner. Recheck it after acquiring the phase publication.
        if (restricted_turn.load_acquire()!=id) continue;
        auto& slot=*(preempt ? restricted_preempt_task : restricted_task);
        const auto trap=task_stack(slot);
        const bool context_valid=preempt ?
            X86::ApPreemptContext64::valid(slot.context,UserImageBase,
                UserImageBase+sizeof(RestrictedProgram64::Program),
                UserStackTop-UserStackPages*PageSize,UserStackTop) :
            C::valid(slot.context,UserImageBase,UserImageBase+sizeof(Program),
                UserStackTop-UserStackPages*PageSize,UserStackTop);
        if (!owner(id) || !R::valid_stack(trap) || !R::disjoint(trap,scheduler_stack) ||
            !context_valid ||
            slot.info.state!=State::Ready || cpu.active || cpu.returned.active() ||
            restricted_occupants.exchange_acq_rel(1)!=0) return fail();
        // Retain the lease on every uncertain hardware failure. No other
        // CPU may infer safe departure from an unsuccessful execute().
        if (cpu.execution_lease.generation ||
            !process_authority.claim(id,cpu.execution_lease)) return fail();
        Smp::ProcessLifetime::Lease payload_lease{};
        auto& lifetime=lifetime_of(slot);
        Slot* selected=nullptr;
        if (!process_scheduler.claim_if(id,restricted_ticket,PayloadClaim{id,selected,payload_lease}) ||
            selected!=&slot ||
            !Smp::same_task(restricted_ticket.task,slot.scheduler_task)) return fail();
        X86::DescriptorTablePointer64 old_idt{},observed_idt{};
        asm volatile("sidt %0" : "=m"(old_idt));
        const auto old_rsp0=resource.descriptors().tss().rsp0;
        if (old_rsp0!=resource.kernel_stack_top() ||
            !resource.set_active_kernel_stack(old_rsp0,trap.top)) return fail();
        if (preempt) {
            if (!cpu.timer.acquired() &&
                (!Platform::SmpFixture::LocalApic(restricted_apic_base).prepare_receiver(cpu.apic_id) ||
                 !cpu.timer.acquire(restricted_apic_base,cpu.apic_id))) return fail();
            asm volatile("lidt %0" :: "m"(cpu.preempt_idt.pointer()) : "memory");
        } else {
            asm volatile("lidt %0" :: "m"(cpu.idt.pointer()) : "memory");
        }
        uint64_t old_cr0=0;
        asm volatile("mov %%cr0, %0" : "=r"(old_cr0));
        const uint64_t old_cr4=X86::ProcessFpu64::read_cr4();
        if (!VirtualMemory::activate(slot.space)) return fail();
        if (preempt) {
            if (!cpu.floating_point.enter(slot.floating_point)) return fail();
        } else {
            const uint64_t restricted_cr0=old_cr0|(1ULL<<3);
            asm volatile("mov %0, %%cr0" :: "r"(restricted_cr0) : "memory");
        }
        slot.info.state=State::Running;
        slot.info.reason=StopReason::None;
        ++slot.info.dispatches;
        cpu.return_rsp=0;
        cpu.preempting=preempt;
        cpu.active=true;
        if (preempt && !cpu.timer.arm()) {
            cpu.timer.mask_after_failure();
            if (!cpu.floating_point.leave(slot.floating_point)) return fail();
            return fail();
        }
        restricted_checkpoint.store_release(3);
        uintptr_t before=0,after=0;
        asm volatile("mov %%rsp, %0" : "=r"(before) :: "memory");
        if (preempt) ap_enter_preemptible_user64(&slot.context,&cpu.return_rsp);
        else ap_enter_user64(&slot.context,&cpu.return_rsp);
        asm volatile("mov %%rsp, %0" : "=r"(after) :: "memory");
        if (cpu.active || cpu.floating_point.active() || before!=after || !owner(id) ||
            VirtualMemory::active_directory()!=slot.space.directory ||
            !cpu.returned.finish(cpu.apic_id,after,true) ||
            (preempt && (cpu.timer.armed() || cpu.timer.deliveries()!=cpu.preemptions+1))) {
            if (preempt) cpu.timer.mask_after_failure();
            return fail();
        }
        VirtualMemory::activate_kernel();
        asm volatile("mov %0, %%cr0" :: "r"(old_cr0) : "memory");
        asm volatile("lidt %0" :: "m"(old_idt) : "memory");
        if (!resource.set_active_kernel_stack(trap.top,old_rsp0)) return fail();
        asm volatile("sidt %0" : "=m"(observed_idt));
        uint64_t observed_cr0=0;
        asm volatile("mov %%cr0, %0" : "=r"(observed_cr0));
        Smp::TaskSnapshot snapshot{};
        if (!owner(id) || VirtualMemory::active_directory()!=restricted_root ||
            observed_cr0!=old_cr0 || X86::ProcessFpu64::read_cr4()!=old_cr4 ||
            (preempt && cpu.fpu_restorations!=cpu.preemptions+1) ||
            observed_idt.base!=old_idt.base ||
            observed_idt.limit!=old_idt.limit ||
            !process_scheduler.inspect(slot.scheduler_task,snapshot) ||
            snapshot.state!=Smp::TaskState::Stopping || snapshot.cpu!=id ||
            process_scheduler.migrate(slot.scheduler_task,next_cpu(id))) return fail();
        const bool terminal=slot.info.state==State::Exited;
        const auto completed_ticket=restricted_ticket;
        const auto completed_task=slot.scheduler_task;
        Smp::WaitTicket wait{};
        // Hardware restoration is complete. Clear local references and
        // release payload ownership before publishing Ready or Terminal.
        if (!process_scheduler.complete_stop_commit(completed_ticket,wait,[&](const Smp::WaitTicket& prepared) noexcept {
            if (prepared.generation) invalid_process_return();
       slot.scheduler_wait=prepared;
            restricted_ticket={};
            cpu.return_rsp=0;
            cpu.preempting=false;
            if (!lifetime.release(id,payload_lease)) invalid_process_return();
        }) || wait.generation || process_scheduler.complete_stop(completed_ticket,wait)) return fail();
        // No mutable process payload access after ownership release.
        if (preempt) ++cpu.preemptions;
        else ++cpu.dispatches;
        if (!terminal && next_cpu(id)!=id &&
            !process_scheduler.migrate(completed_task,next_cpu(id))) return fail();
        if (!process_authority.depart(id,cpu.execution_lease)) return fail();
        cpu.execution_lease={};
        if (restricted_occupants.exchange_acq_rel(0)!=1) return fail();
        restricted_checkpoint.store_release(6);
        if (terminal && preempt) {
            // All serial dispatches have stopped. Publish the independent
            // per-AP queues before releasing the concurrent phase.
            for (uint32_t target=1;target<restricted_count;++target) {
                if (!process_scheduler.migrate(concurrent_cpus[target].task,target)) return fail();
            }
            restricted_preempt_done.store_release(1);
        } else if (terminal) {
            const auto handle=restricted_preempt_task->scheduler_task;
            if (!process_scheduler.migrate(handle,1) ||
                !process_scheduler.configure_initial_affinity(handle,((1u<<restricted_count)-1u)&~1u)) return fail();
            // Invalidate the previous phase's owner before publishing
            // the new phase. No AP may claim during this transition.
            restricted_turn.store_release(0);
            restricted_done.store_release(1);
            restricted_turn.store_release(1);
        } else restricted_turn.store_release(next_cpu(id));
    }
    if (!cpu.timer.acquired() || cpu.timer.armed() ||
        cpu.preemptions!=Rounds || cpu.fpu_restorations!=Rounds ||
        cpu.floating_point.active() || cpu.timer.deliveries()!=Rounds || !cpu.timer.release()) return fail();
    if (!execute_concurrent(id,resource)) return fail();
    return !restricted_failed.load_acquire() && owner(id) && !cpu.active &&
           !cpu.returned.active() && VirtualMemory::active_directory()==restricted_root &&
           resource.descriptors().tss().rsp0==resource.kernel_stack_top();
}

bool revoke_completed(uint32_t confirmed_mask) noexcept {
    if (!Manager::ready() || Manager::current_pid() || !restricted_count ||
        restricted_failed.load_acquire() || !restricted_done.load_acquire() ||
        !restricted_preempt_done.load_acquire() || restricted_occupants.load_acquire() ||
        VirtualMemory::active_directory()!=restricted_root) return false;
    const uint32_t expected=(1u<<restricted_count)-1u;
    if (confirmed_mask!=expected || concurrent_departed.load_acquire()!=(expected&~1u)) return false;
    for (uint32_t id=1;id<restricted_count;++id) {
        const auto& cpu=restricted_cpus[id];
        const auto& local=concurrent_cpus[id];
        if (local.active || local.running || local.ticket.generation ||
            local.payload.sequence || local.service_ticket.sequence ||
            proxy_served[id]!=ConcurrentRounds || proxy_ready[id].load_acquire()!=ConcurrentRounds ||
            local.traps!=ConcurrentDispatches ||
            local.completed!=ConcurrentDispatches) return false;
        if (cpu.execution_lease.generation || cpu.active || cpu.preempting ||
            cpu.returned.active() || cpu.return_rsp || cpu.floating_point.active() ||
            cpu.timer.acquired() || cpu.timer.armed() || process_scheduler.queued(id)) return false;
        Smp::TaskHandle current{};
        if (process_scheduler.current(id,current)) return false;
    }
    const auto flags=X86::save_and_disable_interrupts();
    Smp::ExecutionAuthority::Snapshot snapshot{};
    bool ok=process_authority.snapshot(snapshot) && snapshot.prepared==expected &&
        snapshot.authorized==expected && !snapshot.active && !snapshot.draining && !snapshot.uncertain;
    if (ok && expected!=1u) {
        const uint32_t mask=expected&~1u;
        ok=process_authority.begin_revoke(0,mask) &&
           process_authority.finish_revoke(0,mask,confirmed_mask);
    }
    ok=ok && process_authority.snapshot(snapshot) && snapshot.authorized==1u &&
        !snapshot.active && !snapshot.draining && !snapshot.uncertain;
    X86::restore_interrupts(flags);
    return ok;
}

bool verify_and_reclaim(uint32_t count) noexcept {
    if (!count || count!=restricted_count || !Manager::ready() || Manager::current_pid() ||
        restricted_failed.load_acquire() || !restricted_done.load_acquire() ||
        restricted_occupants.load_acquire() || VirtualMemory::active_directory()!=restricted_root) return false;
    // Require completed registry acceptance before final reclamation.
    if (restricted_registry_gate.load_acquire()!=(count>1 ? 2u : 0u) ||
        process_registry.count()!=(count>1 ? count+1u : 0u)) return false;
    // Resource retirement is forbidden until execution authorization has
    // returned to the BSP-only baseline after actual worker completion.
    const auto authority_flags=X86::save_and_disable_interrupts();
    Smp::ExecutionAuthority::Snapshot authority{};
    const bool revoked=process_authority.snapshot(authority) && authority.authorized==1u &&
        !authority.active && !authority.draining && !authority.uncertain;
    X86::restore_interrupts(authority_flags);
    if (!revoked) return false;
    // Actual revoked APs must no longer acquire execution leases, even
    // though their permanently retained private resources remain prepared.
    for (uint32_t id=1;id<count;++id) {
        Smp::ExecutionAuthority::Lease denied{};
        const auto flags=X86::save_and_disable_interrupts();
        const bool rejected=!process_authority.claim(id,denied) &&
            !process_authority.management_allowed(id);
        X86::restore_interrupts(flags);
        if (!rejected || denied.generation) return false;
    }
    if (count==1) return !restricted_task && !restricted_pid &&
        !restricted_preempt_task && !restricted_preempt_pid;
    if (!restricted_preempt_done.load_acquire() || !restricted_preempt_task ||
        restricted_preemptions!=iteration_count() || !restricted_progress ||
        !restricted_preempt_task->context.rax || !restricted_arithmetic_samples ||
        !X86::ProcessFpu64::CpuSession::equal_state(restricted_preempt_task->floating_point.image,
                                                  restricted_fpu_expected)) return false;
    if (!restricted_task || restricted_ticket.generation || restricted_denials!=1 ||
        restricted_yields!=iteration_count()) return false;
    uint32_t dispatches=0;
    for (uint32_t id=1;id<count;++id) {
        const auto& cpu=restricted_cpus[id];
        if (cpu.execution_lease.generation || cpu.active || cpu.preempting || cpu.returned.active() || cpu.return_rsp ||
            cpu.floating_point.active() || cpu.fpu_restorations!=Rounds ||
            cpu.dispatches<Rounds || cpu.preemptions!=Rounds || cpu.timer.acquired() ||
            cpu.timer.armed() || cpu.timer.deliveries()!=Rounds || process_scheduler.queued(id)) return false;
        Smp::TaskHandle current{};
        if (process_scheduler.current(id,current)) return false;
        dispatches+=cpu.dispatches;
    }
    ProcessInfo info{};
    Smp::TaskSnapshot snapshot{};
    const auto handle=restricted_task->scheduler_task;
    if (dispatches!=iteration_count()+2 || !Manager::inspect(restricted_pid,info) ||
        info.state!=State::Exited || info.reason!=StopReason::Exit ||
        info.exit_code!=iteration_count() || info.dispatches!=dispatches ||
        !process_scheduler.inspect(handle,snapshot) || snapshot.state!=Smp::TaskState::Terminal ||
        snapshot.cpu!=Smp::NoCpu || snapshot.dispatch_generation!=dispatches ||
        process_scheduler.migrate(handle,1)) return false;
    const auto preempt_handle=restricted_preempt_task->scheduler_task;
    ProcessInfo preempt_info{};
    if (!Manager::inspect(restricted_preempt_pid,preempt_info) ||
        preempt_info.state!=State::Exited || preempt_info.reason!=StopReason::QuantumExpired ||
        preempt_info.exit_code!=iteration_count() || preempt_info.dispatches!=iteration_count() ||
        preempt_info.cpu_ticks!=iteration_count() ||
        !process_scheduler.inspect(preempt_handle,snapshot) || snapshot.state!=Smp::TaskState::Terminal ||
        snapshot.cpu!=Smp::NoCpu || snapshot.dispatch_generation!=iteration_count() ||
        process_scheduler.migrate(preempt_handle,1) || process_scheduler.queued(0)) return false;
    // Every round must contain a real trap from every participating AP.
    // No task may be reclaimed until all independent hardware sessions
    // have departed and the BSP-only authority has been restored.
    if (concurrent_departed.load_acquire()!=concurrent_mask()) return false;
    for (uint32_t round=0;round<ConcurrentDispatches;++round) {
        if (concurrent_arrivals[round].load_acquire()!=concurrent_mask()) return false;
    }
    for (uint32_t id=1;id<count;++id) {
        const auto& local=concurrent_cpus[id];
        ProcessInfo concurrent_info{};
        if (!local.pid || !local.task.generation || local.active || local.running ||
            local.ticket.generation || local.payload.sequence ||
            local.traps!=ConcurrentDispatches || local.completed!=ConcurrentDispatches ||
            !Manager::inspect(local.pid,concurrent_info) || concurrent_info.pid!=local.pid ||
            concurrent_info.state!=State::Exited || concurrent_info.reason!=StopReason::Exit ||
            concurrent_info.exit_code!=concurrent_token(id) ||
            concurrent_info.dispatches!=ConcurrentDispatches ||
            !process_scheduler.inspect(local.task,snapshot) ||
            snapshot.state!=Smp::TaskState::Terminal || snapshot.cpu!=Smp::NoCpu ||
            snapshot.dispatch_generation!=ConcurrentDispatches ||
        snapshot.wait_generation!=ConcurrentRounds ||
            local.service_ticket.sequence || proxy_served[id]!=ConcurrentRounds ||
            process_scheduler.migrate(local.task,id)) return false;
    }
    restricted_checkpoint.store_release(8);
    // AP startup and other fixtures allocate resources after preparation.
    // Measure the actual release against this task's allocation delta,
    // not against the earlier global physical-memory snapshot.
    const auto before=PhysicalMemory::stats();
    if (before.allocated_pages<restricted_pages) return false;
    for (uint32_t id=1;id<count;++id) {
        auto& local=concurrent_cpus[id];
        ProcessInfo retired{};
        if (!Manager::reap(local.pid) || Manager::inspect(local.pid,retired) ||
            process_scheduler.inspect(local.task,snapshot) ||
            process_scheduler.terminate(local.task)) return false;
        local.pid=0;
        local.task={};
    }
    if (process_registry.count()!=2) return false;
    if (!Manager::reap(restricted_pid) || Manager::inspect(restricted_pid,info) ||
        process_scheduler.inspect(handle,snapshot) ||
        !Manager::reap(restricted_preempt_pid) || Manager::inspect(restricted_preempt_pid,preempt_info) ||
        process_scheduler.inspect(preempt_handle,snapshot) ||
        !process_scheduler.reconfigure_idle((1u<<count)-1u,1)) return false;
    restricted_preempt_task=nullptr;
    restricted_preempt_pid=0;
    restricted_task=nullptr;
    restricted_pid=0;
    const auto after=PhysicalMemory::stats();
    const bool reclaimed=process_registry.count()==0 &&
        after.free_pages==before.free_pages+restricted_pages &&
           after.allocated_pages==before.allocated_pages-restricted_pages &&
           after.reserved_pages==before.reserved_pages && after.total_pages==before.total_pages;
    if (reclaimed) restricted_checkpoint.store_release(9);
    return reclaimed;
}

}
#endif

#if defined(YUANXIANGOS_SMP_FIXTURE)
namespace YuanxiangOS::Process::RestrictedDispatch64 {
uint32_t checkpoint() noexcept { return restricted_checkpoint.load_acquire(); }
}
#endif
