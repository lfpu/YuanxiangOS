#include "boot_info.h"
#include "../port.h"
#include "../arch/x86/gdt.h"

extern "C" int main();
extern "C" uint8_t stack_top[];

extern "C" {
uint32_t multiboot_info_ptr = 0;
uint32_t multiboot_boot_magic = 0;
}

namespace {
void serial_initialize() {
    outb(0x3F9, 0);
    outb(0x3FB, 0x80);
    outb(0x3F8, 1);
    outb(0x3F9, 0);
    outb(0x3FB, 3);
    outb(0x3FA, 0xC7);
    outb(0x3FC, 0x0B);
}
void serial_text(const char* text) {
    while (*text) {
        for (uint32_t spin = 0; spin < 100000u; ++spin) {
            if (inb(0x3FD) & 0x20u) {
                outb(0x3F8, static_cast<uint8_t>(*text));
                break;
            }
        }
        ++text;
    }
}
[[noreturn]] void halt() {
    for (;;) asm volatile("cli; hlt" ::: "memory");
}
}

extern "C" [[noreturn]] void kernel_entry64(uint32_t magic, uintptr_t address) {
    serial_initialize();
    serial_text("[BOOT64] Native AMD64 kernel entry\r\n");
    if (!YuanxiangOS::Boot::normalize(magic, address)) {
        serial_text("[BOOT64] FAIL: invalid Multiboot2 information\r\n");
        halt();
    }
    // Bootstrap paging still maps the first physical page here.
    // Permanent VMM initialization must continue to leave it unmapped.
    YuanxiangOS::Boot::capture_legacy_memory_bounds();
    const uintptr_t normalized = reinterpret_cast<uintptr_t>(YuanxiangOS::Boot::info());
    if (!normalized || normalized > UINT32_MAX) {
        serial_text("[BOOT64] FAIL: normalized boot view outside compatibility range\r\n");
        halt();
    }
    // Preserve existing consumers of the normalized Multiboot1-style view.
    // The actual firmware handoff remains Multiboot2.
    multiboot_info_ptr = static_cast<uint32_t>(normalized);
    multiboot_boot_magic = MultibootBootMagic;
    if (!YuanxiangOS::X86::GDT::initialize(reinterpret_cast<uintptr_t>(stack_top))) {
        serial_text("[BOOT64] FAIL: GDT or TSS initialization\r\n");
        halt();
    }
    serial_text("[BOOT64] Multiboot2 normalized; GDT64 ready\r\n");
    serial_text("[CPU-RUNTIME] BSP GDT TSS IST ACTIVE PASS\r\n");
    const auto& boot_state = YuanxiangOS::Boot::state();
    if (boot_state.firmware_bits == 64) serial_text("[BOOT64] Firmware: UEFI x64\r\n");
    else if (boot_state.firmware_bits == 32) serial_text("[BOOT64] Firmware: UEFI IA32\r\n");
    else serial_text("[BOOT64] Firmware: no EFI system table reported\r\n");
    if (YuanxiangOS::Boot::mode() == YuanxiangOS::Boot::Mode::Headless) {
        serial_text("[BOOT64] Mode: HEADLESS\r\n");
    } else if (!YuanxiangOS::Boot::state().framebuffer_available) {
        serial_text("[BOOT64] No supported firmware framebuffer\r\n");
        if (boot_state.firmware_bits) {
            serial_text("[BOOT64] Safe stop: legacy VGA fallback is not assumed on UEFI hardware\r\n");
            halt();
        }
    }
    main();
    halt();
}
