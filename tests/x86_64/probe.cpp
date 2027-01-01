#include "../../kernel/fs.h"
#include "../../kernel/multiboot.h"
#include <stdint.h>
#include <stddef.h>
#include "../../kernel/boot/boot_info.h"
#include "../../kernel/arch/x86/gdt.h"
#include "../../kernel/memory/physical_memory.h"
#include "../../kernel/memory/kernel_heap.h"
#include "../../kernel/memory/virtual_memory.h"
#include "../../kernel/loader/elf_loader.h"
#include "../../kernel/loader/user_manifest.h"
#include "../../kernel/loader/elf64.h"
#include "../../sdk/include/yuanxiangos/compatibility_v1.h"

extern "C" const uint8_t _binary_relocation_probe_xap_start[];
extern "C" const uint8_t _binary_relocation_probe_xap_end[];
extern "C" const uint8_t _binary_counter_module_xap_start[];
extern "C" const uint8_t _binary_counter_module_xap_end[];
extern "C" const uint8_t _binary_counter_user_xap_start[];
extern "C" const uint8_t _binary_counter_user_xap_end[];
#include "../../kernel/idt.h"
#include "../../kernel/process/process.h"
#include "../../kernel/process/user_memory.h"
#include "../../kernel/process/gui_ipc.h"
#include "../../kernel/loader/user_elf_loader.h"

extern "C" const uint8_t _binary_user_probe_xap_start[];
extern "C" const uint8_t _binary_user_probe_xap_end[];
extern "C" uint8_t stack_top[];

static_assert(sizeof(void*) == 8, "Native x86-64 pointer size required");
static_assert(sizeof(uintptr_t) == 8, "64-bit uintptr_t required");
static_assert(sizeof(long) == 8, "LP64 required");

namespace {
constexpr uint16_t Com1 = 0x3F8;
void out(uint16_t port, uint8_t value) {
    asm volatile("outb %0, %1" :: "a"(value), "Nd"(port));
}
uint8_t in(uint16_t port) {
    uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
void serial_init() {
    out(Com1 + 1, 0);
    out(Com1 + 3, 0x80);
    out(Com1, 1);
    out(Com1 + 1, 0);
    out(Com1 + 3, 3);
    out(Com1 + 2, 0xC7);
    out(Com1 + 4, 0x0B);
}
void print(const char* text) {
    while (*text) {
        for (uint32_t attempt = 0; attempt < 100000; ++attempt) {
            if (in(Com1 + 5) & 0x20) {
                out(Com1, static_cast<uint8_t>(*text));
                break;
            }
        }
        ++text;
    }
}
uint64_t efer() {
    uint32_t low, high;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0xC0000080u));
    return (static_cast<uint64_t>(high) << 32) | low;
}
}

extern "C" void probe_main(uint32_t magic, uintptr_t boot_info) {
    serial_init();
    uint64_t cr0, cr3, cr4;
    uint16_t cs;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    asm volatile("mov %%cr3, %0" : "=r"(cr3));
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    asm volatile("mov %%cs, %0" : "=r"(cs));
    print("[X64] Native C++ entry reached\r\n");
    const uint64_t mode = efer();
    if ((mode & 0x500u) != 0x500u || !(cr0 & (1ULL << 31)) ||
        !(cr4 & (1ULL << 5)) || (cr3 & 0xFFFu) || cs != 0x08 ||
        magic != 0x36D76289u || !boot_info || (boot_info & 7u)) {
        print("[X64] FAIL: invalid boot state\r\n");
        out(0xF4, 0x11);
        return;
    }
    const auto* words = reinterpret_cast<const volatile uint32_t*>(boot_info);
    if (words[0] < 16 || words[1] != 0 || words[0] > 0x100000000ULL - boot_info) {
        print("[X64] FAIL: invalid Multiboot2 information\r\n");
        out(0xF4, 0x11);
        return;
    }
    if (!YuanxiangOS::Boot::normalize(magic, boot_info)) {
        print("[BOOTINFO] FAIL: normalization\r\n");
        out(0xF4, 0x11);
        return;
    }
    const auto* normalized = YuanxiangOS::Boot::info();
    const auto& state = YuanxiangOS::Boot::state();
    if (!normalized || !state.memory_ranges || !(normalized->flags & MultibootMemoryMapFlag) || !normalized->mmap_addr || normalized->mmap_length != (state.memory_ranges + 1u) * sizeof(MultibootMemoryMapEntry)) {
        print("[BOOTINFO] FAIL: normalized memory map\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[BOOTINFO] PASS: normalized memory map and bounded tags\r\n");
    print(state.framebuffer_available ? "[BOOTINFO] Framebuffer available\r\n" : "[BOOTINFO] No supported framebuffer\r\n");
    if (!YuanxiangOS::X86::GDT::initialize(reinterpret_cast<uintptr_t>(stack_top))) {
        print("[GDT64] FAIL: GDT or TSS validation\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[GDT64] PASS: 64-bit descriptors, TSS, RSP0 and IST\r\n");

    using namespace YuanxiangOS::Memory;
    if (!PhysicalMemory::init(MultibootBootMagic, normalized) || !PhysicalMemory::self_test()) {
        print("[PMM64] FAIL: physical allocator\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[PMM64] PASS: physical allocation, alignment and release\r\n");
    if (!KernelHeap::init(256) || !KernelHeap::self_test()) {
        print("[HEAP64] FAIL: native heap\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[HEAP64] PASS: native heap allocation and coalescing\r\n");
    if (!VirtualMemory::initialize()) {
        print("[VMM64] FAIL: four-level paging initialization\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[VMM64] Permanent PML4 active\r\n");
    if (!VirtualMemory::self_test()) {
        print("[VMM64] FAIL: address-space self-test\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[VMM64] PASS: isolation, permissions, high virtual addresses and reclamation\r\n");
    multiboot_info_ptr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(normalized));
    multiboot_boot_magic = MultibootBootMagic;
    FS::init();
    if (!FS::find("/README.TXT")) {
        print("[FS64] FAIL: production filesystem initialization\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[FS64] PASS: production read-only filesystem initialized\r\n");
    IDT::init();
    print("[IDT64] Native interrupt table loaded\r\n");
    if (!YuanxiangOS::Process::UserMemory::self_test()) {
        print("[USERMEM64] FAIL: user memory access\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[USERMEM64] PASS: bounded user memory access\r\n");
    if (!YuanxiangOS::Loader::UserElfLoader::self_test()) {
        print("[ELF64] FAIL: executable validation\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[ELF64] PASS: native executable validation and malformed image rejection\r\n");
    if (!YuanxiangOS::Process::GuiIPC::self_test()) {
        print("[GUIIPC64] FAIL: GUI IPC validation\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[GUIIPC64] PASS: GUI IPC self-test\r\n");
    if (!YuanxiangOS::Process::Manager::initialize()) {
        print("[PROCESS64] FAIL: process manager initialization\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[PROCESS64] Manager initialized; starting Ring 3 tests\r\n");
    if (!YuanxiangOS::Process::Manager::self_test()) {
        print("[PROCESS64] FAIL: native process execution\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[PROCESS64] PASS: native Ring 3 process self-test\r\n");

    using YuanxiangOS::Process::Manager;
    using YuanxiangOS::Process::ProcessInfo;
    using YuanxiangOS::Process::State;
    const auto before_elf = PhysicalMemory::stats();
    const uintptr_t image_size = reinterpret_cast<uintptr_t>(_binary_user_probe_xap_end) - reinterpret_cast<uintptr_t>(_binary_user_probe_xap_start);
    const uint32_t elf_pid = image_size <= UINT32_MAX ? Manager::create_elf_process(_binary_user_probe_xap_start, static_cast<uint32_t>(image_size)) : 0;
    ProcessInfo elf_info = {};
    bool elf_pass = false;
    if (elf_pid) {
        for (uint32_t attempt = 0; attempt < 128; ++attempt) {
            if (!Manager::dispatch_one() || !Manager::inspect(elf_pid, elf_info)) break;
            if (elf_info.state == State::Faulted) break;
            if (elf_info.state == State::Exited) {
                elf_pass = elf_info.exit_code == 0;
                break;
            }
        }
        if (elf_info.state != State::Exited && elf_info.state != State::Faulted) {
            Manager::terminate(elf_pid, 255);
        }
        if (!Manager::reap(elf_pid)) elf_pass = false;
    }
    const auto after_elf = PhysicalMemory::stats();
    if (!elf_pass || before_elf.free_pages != after_elf.free_pages || before_elf.allocated_pages != after_elf.allocated_pages) {
        print("[ELF64-EXEC] FAIL: independent application execution or reclamation\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("\r\n[ELF64-EXEC] PASS: independent SDK executable, high addresses, DATA/BSS, syscalls and reclamation\r\n");

    using namespace YuanxiangOS::Loader;
    const auto before_module = PhysicalMemory::stats();
    const uint32_t relocation_bytes = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(_binary_relocation_probe_xap_end) - reinterpret_cast<uintptr_t>(_binary_relocation_probe_xap_start));
    LoadedImage relocated = {};
    if (ElfLoader::validate(_binary_relocation_probe_xap_start, relocation_bytes) != YuanxiangOS::Result::Ok ||
        ElfLoader::load(_binary_relocation_probe_xap_start, relocation_bytes, &relocated) != YuanxiangOS::Result::Ok) {
        print("[RELA64] FAIL: module validation or loading\r\n");
        out(0xF4, 0x11);
        return;
    }
    using RelocationEntry = uint32_t (*)();
    const auto relocation_entry = reinterpret_cast<RelocationEntry>(relocated.entry);
    const bool relocation_pass = relocation_entry() == 0;
    if (!ElfLoader::unload(&relocated) || !relocation_pass) {
        print("[RELA64] FAIL: relocated pointer or unload\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[RELA64] PASS: R_X86_64_RELATIVE, explicit addend and native pointer execution\r\n");

    const uint32_t module_bytes = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(_binary_counter_module_xap_end) - reinterpret_cast<uintptr_t>(_binary_counter_module_xap_start));
    LoadedImage module = {};
    if (ElfLoader::load(_binary_counter_module_xap_start, module_bytes, &module) != YuanxiangOS::Result::Ok) {
        print("[MODULE64] FAIL: Counter module load\r\n");
        out(0xF4, 0x11);
        return;
    }
    namespace ABI = YuanxiangOS::ModuleABI;
    const auto host = ABI::compatibility_host_info();
    ABI::ModuleInfo module_info = {};
    const auto query = reinterpret_cast<ABI::QueryEntry>(module.entry);
    const bool module_pass = query(&host, &module_info) == 0 &&
        module_info.manifest.magic == ABI::Magic &&
        module_info.manifest.abi_version == ABI::Version &&
        module_info.manifest.struct_size == sizeof(ABI::Manifest) &&
        module_info.callbacks.struct_size == sizeof(ABI::Callbacks) &&
        ElfLoader::contains(module, module_info.callbacks.on_create, 1, YuanxiangOS::ELF64::FlagExecute) &&
        ElfLoader::contains(module, module_info.callbacks.on_draw, 1, YuanxiangOS::ELF64::FlagExecute) &&
        ElfLoader::contains(module, module_info.callbacks.on_destroy, 1, YuanxiangOS::ELF64::FlagExecute);
    if (!ElfLoader::unload(&module) || !module_pass) {
        print("[MODULE64] FAIL: native module ABI or callback ranges\r\n");
        out(0xF4, 0x11);
        return;
    }
    const auto after_module = PhysicalMemory::stats();
    if (before_module.free_pages != after_module.free_pages || before_module.allocated_pages != after_module.allocated_pages) {
        print("[MODULE64] FAIL: physical page reclamation\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[MODULE64] PASS: trusted Counter entry, native callback ABI and reclamation\r\n");

    YuanxiangOS::UserABI::Manifest manifest = {};
    const uint32_t counter_bytes = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(_binary_counter_user_xap_end) - reinterpret_cast<uintptr_t>(_binary_counter_user_xap_start));
    if (!UserManifest::self_test() ||
        !UserManifest::read(_binary_counter_user_xap_start, counter_bytes, manifest) ||
        manifest.app_id != 4u || manifest.abi_version != YuanxiangOS::UserABI::Version ||
        UserManifest::read(_binary_counter_module_xap_start, module_bytes, manifest)) {
        print("[MANIFEST64] FAIL: native application metadata\r\n");
        out(0xF4, 0x11);
        return;
    }
    print("[MANIFEST64] PASS: ELF64 section metadata, ABI validation and module rejection\r\n");
    print("[X64] PASS: Long Mode, PAE, paging, LP64 and Multiboot2 handoff\r\n");
    out(0xF4, 0x10);
}
