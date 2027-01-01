#include "memory_init.h"
#include "../graphics/boot_presentation_checkpoint.h"
#include "physical_memory.h"
#include "virtual_memory.h"
#include "../platform/dma_test.h"
#include "../platform/clock.h"
#include "../platform/irq.h"
#if defined(__x86_64__)
#include "../drivers/virtio/split_queue_test.h"
#endif
#include "../process/process.h"
#include "../process/user_memory.h"
#include "../process/gui_ipc.h"
#include "../loader/user_elf_loader.h"
#include "kernel_heap.h"
#include "../loader/loader_test.h"
#include "../port.h"
#include "../arch/x86/gdt.h"

extern "C" uint8_t stack_top[];

namespace YuanxiangOS {
namespace Memory {
namespace {

constexpr uint16_t Com1 = 0x3F8;
bool memory_ready = false;

void serial_char(char c) {
    for (uint32_t i = 0; i < 100000u; ++i) {
        if (inb(Com1 + 5) & 0x20u) {
            outb(Com1, static_cast<uint8_t>(c));
            return;
        }
    }
}

void serial_text(const char* text) {
    while (*text) serial_char(*text++);
}

void serial_number(uint32_t value) {
    char digits[10];
    uint32_t n = 0;
    do {
        digits[n++] = static_cast<char>('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n) serial_char(digits[--n]);
}

void metric(const char* name, uint32_t value) {
    serial_text(name);
    serial_number(value);
    serial_text("\r\n");
}

} // namespace

bool initialize(bool graphical) {
    if (memory_ready) return true;
    serial_text("[MEM] Initializing memory management\r\n");
    const auto* info = reinterpret_cast<const MultibootInfo*>(multiboot_info_ptr);
    if (!PhysicalMemory::init(multiboot_boot_magic, info)) {
        serial_text("[PMM] INIT FAILED\r\n");
        return false;
    }
    const PhysicalMemoryStats ps = PhysicalMemory::stats();
    metric("[PMM] total_pages=", ps.total_pages);
    metric("[PMM] free_pages=", ps.free_pages);
    metric("[PMM] reserved_pages=", ps.reserved_pages);
    metric("[PMM] allocated_pages=", ps.allocated_pages);
    if (!PhysicalMemory::self_test()) {
        serial_text("[PMM] SELF TEST FAILED\r\n");
        return false;
    }
    serial_text("[PMM] SELF TEST PASS\r\n");
    if (!KernelHeap::init(256)) {
        serial_text("[HEAP] INIT FAILED\r\n");
        return false;
    }
    if (!KernelHeap::self_test()) {
        serial_text("[HEAP] SELF TEST FAILED\r\n");
        return false;
    }
    const HeapStats hs = KernelHeap::stats();
    metric("[HEAP] capacity=", hs.capacity);
    metric("[HEAP] free_bytes=", hs.free_bytes);
    metric("[HEAP] allocated_blocks=", hs.allocated_blocks);
    metric("[HEAP] free_blocks=", hs.free_blocks);
    metric("[PMM] free_pages_after_heap=", PhysicalMemory::stats().free_pages);
    serial_text("[HEAP] SELF TEST PASS\r\n");
    // Validate the loader before enabling trusted executable modules.
    if (!YuanxiangOS::Loader::self_test()) {
        serial_text("[ELF] SELF TEST FAILED\r\n");
        return false;
    }
    serial_text("[ELF] SELF TEST PASS\r\n");
    if (!YuanxiangOS::X86::GDT::initialize(reinterpret_cast<uintptr_t>(stack_top))) {
        serial_text("[GDT] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[GDT] SELF TEST PASS\r\n");
    serial_text("[TSS] READY\r\n");
    const uint32_t pages_before_vmm = PhysicalMemory::stats().free_pages;
    if (!VirtualMemory::initialize()) {
        serial_text("[VMM] INIT FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[VMM] PAGING ENABLED\r\n");
    if (!VirtualMemory::self_test()) {
        serial_text("[VMM] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    metric("[VMM] directory=", VirtualMemory::kernel_directory());
    metric("[VMM] paging_pages=", pages_before_vmm - PhysicalMemory::stats().free_pages);
    serial_text("[VMM] SELF TEST PASS\r\n");
#if defined(__x86_64__)
    if (!YuanxiangOS::Platform::dma_self_test()) {
        serial_text("[DMA] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[DMA] SELF TEST PASS\r\n");
    if (!YuanxiangOS::Virtio::split_queue_self_test()) {
        serial_text("[VIRTQUEUE] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[VIRTQUEUE] SELF TEST PASS\r\n");
#endif
    if (!YuanxiangOS::Process::Manager::initialize()) {
        serial_text("[PROC] INIT FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[PROC] INITIALIZED\r\n");
#if defined(__x86_64__)
    if (!Platform::Clock::ready() || !Platform::Clock::arithmetic_self_test() ||
        !Platform::IrqController::enabled(Platform::IrqController::Timer) ||
        Platform::IrqController::set_enabled(16, true) ||
        Platform::IrqController::set_enabled(Platform::IrqController::Cascade, true)) {
        serial_text("[PLATFORM] CLOCK IRQ SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[CLOCK] PIT 100 HZ READY\r\n");
    serial_text("[IRQ] PIC READY\r\n");
    const uint64_t clock_before_process_test = Platform::Clock::ticks64();
#endif
    if (!YuanxiangOS::Process::UserMemory::self_test()) {
        serial_text("[USERMEM] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[USERMEM] SELF TEST PASS\r\n");
    if (!YuanxiangOS::Loader::UserElfLoader::self_test()) {
        serial_text("[USERELF] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[USERELF] SELF TEST PASS\r\n");
    if (graphical) {
        if (!YuanxiangOS::Process::GuiIPC::self_test()) {
            serial_text("[GUIIPC] SELF TEST FAILED\r\n");
            while (true) asm volatile("cli; hlt");
        }
        serial_text("[GUIIPC] SELF TEST PASS\r\n");
    } else {
        serial_text("[GUIIPC] SELF TEST SKIPPED HEADLESS\r\n");
    }
    BootPresentation::checkpoint("Checking user-mode execution");
    if (!YuanxiangOS::Process::Manager::self_test()) {
        serial_text("[PROC] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[PROC] RING3 PASS\r\n");
    serial_text("[PROC] ROUND ROBIN PASS\r\n");
    serial_text("[PROC] TIMER PREEMPTION PASS\r\n");
    serial_text("[PROC] PROTECTION FAULTS PASS\r\n");
    serial_text("[PROC] RESOURCE RECLAIM PASS\r\n");
    serial_text("[PROC] SELF TEST PASS\r\n");
    BootPresentation::checkpoint("Process self-tests passed");
#if defined(__x86_64__)
    const auto clock_flags = X86::save_and_disable_interrupts();
    const uint64_t clock_after_process_test = Platform::Clock::ticks64();
    const bool clock_ok = clock_after_process_test > clock_before_process_test &&
        Platform::Clock::ticks() == static_cast<uint32_t>(clock_after_process_test) &&
        Platform::Clock::milliseconds64() == clock_after_process_test * Platform::Clock::TickMilliseconds &&
        YuanxiangOS::Process::Manager::ticks() == Platform::Clock::ticks() &&
        Platform::IrqController::enabled(Platform::IrqController::Timer);
    X86::restore_interrupts(clock_flags);
    if (!clock_ok) {
        serial_text("[CLOCK] SELF TEST FAILED\r\n");
        while (true) asm volatile("cli; hlt");
    }
    serial_text("[CLOCK] SELF TEST PASS\r\n");
#endif
    memory_ready = true;
    serial_text("[MEM] READY\r\n");
    return true;
}

bool ready() { return memory_ready; }

} // namespace Memory
} // namespace YuanxiangOS
