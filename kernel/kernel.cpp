// kernel/kernel.cpp
#include "vga.h"
#include "idt.h"
#include "keyboard.h"
#include "mouse.h"
#include "gui.h"
#include "fs.h"
#include "memory/memory_init.h"
#include "process/user_probe_test.h"
#if defined(__x86_64__)
#include "boot/hardware_diagnostics.h"
#include "net/e1000.h"
#include "net/link.h"
#include "net/ipv4.h"
#if defined(GRAPHOS_USE_LWIP)
#include "net/lwip_port/adapter.h"
#include "net/lwip_port/ssh_service_manager.h"
#endif
#include "boot/boot_info.h"
#endif

extern "C" int main() {
    // 1. 中断
    IDT::init();

    // Initialize graphics before input to use the actual screen dimensions.
    VGA::init();
    if (!VGA::ready()) {
        // Do not write to an invalid or unsupported physical framebuffer.
        while (true) asm volatile("cli; hlt");
    }
    // COM1 is initialized by VGA::init. Initialize memory before IRQs.
    // Built-in applications remain usable if dynamic memory is unavailable.
    GraphOS::Memory::initialize();
    VGA::show_boot_logo();
#if defined(__x86_64__)
    GraphOS::Boot::report_hardware();
#endif
    Keyboard::init();
    Mouse::init();
#if defined(__x86_64__)
    GraphOS::Boot::report_input();
#endif
    FS::init();
    if (!GraphOS::Process::run_user_probe_test()) {
        while (true) asm volatile("cli; hlt");
    }
#if defined(__x86_64__)
    // No supported Ethernet device is a valid configuration.
    if (GraphOS::Net::E1000::initialize() &&
        GraphOS::Net::Link::register_driver({
            GraphOS::Net::E1000::link_up,
            GraphOS::Net::E1000::mac_address,
            GraphOS::Net::E1000::transmit,
            GraphOS::Net::E1000::poll
        })) {
        const auto* boot = GraphOS::Boot::info();
        const char* command_line = nullptr;
        if (boot && (boot->flags & (1u << 2))) {
            command_line = reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline));
        }
        const bool static_configured = GraphOS::Net::IPv4::configure_from_boot(command_line);
#if defined(GRAPHOS_USE_LWIP)
        // Standard boot uses DHCP; preserve explicit static configurations.
        // Invalid or conflicting explicit configuration must not fall back to DHCP.
        if (GraphOS::Net::IPv4::dhcp_requested(command_line) || GraphOS::Net::IPv4::default_dhcp_requested(command_line)) {
            GraphOS::Net::Lwip::initialize(0, 0, 0);
        } else if (static_configured) {
            GraphOS::Net::Lwip::initialize(GraphOS::Net::IPv4::address(),
                GraphOS::Net::IPv4::netmask(), GraphOS::Net::IPv4::gateway());
        }
#else
        (void)static_configured;
#endif
    }
#endif
#if defined(__x86_64__) && defined(GRAPHOS_USE_LWIP) && !defined(GRAPHOS_LWIP_USER_PROBE)
    GraphOS::Net::SSHService::initialize_deployment();
#endif
    IDT::enable_interrupts();
    // 7. GUI
    GUI::init();
    GUI::run();

    while (1) asm volatile("hlt");
    return 0;
}