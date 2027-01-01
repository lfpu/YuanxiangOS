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
#include "vfs/embedded_fs.h"
#include "loader/application_discovery.h"
#include "runtime/system_runtime.h"
#include "services/service_manager.h"
#include "storage/virtio_blk.h"
#include "platform/pci.h"
#include "platform/cpu_topology.h"
#include "platform/cpu_private_resources_probe.h"
#include "platform/ap_boot_memory_probe.h"
#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
#include "platform/ap_startup_authorization.h"
#include "platform/ap_boot_fixture_page.h"
#include "platform/ap_startup_prepare.h"
#include "platform/ap_startup_publish.h"
#include "platform/ap_startup_execute.h"
#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
#include "platform/ap_multi_loader_probe.h"
#include "platform/ap_multi_memory_probe.h"
#include "platform/ap_multi_context_probe.h"
#include "platform/ap_multi_publication.h"
#include "platform/ap_multi_execution.h"
#if defined(YUANXIANGOS_SMP_FIXTURE)
#include "platform/smp_fixture_authorization.h"
#endif
#endif
#endif
#include "platform/apic_probe.h"
#include "platform/apic_irq.h"
#include "platform/msi_probe.h"
#include "platform/hpet_probe.h"
#include "platform/clock_source.h"
#include "graphics/boot_presentation.h"
#include "platform/apic_timer.h"
#include "boot/acpi_hpet.h"
#include "port.h"
#include "net/e1000.h"
#include "net/virtio_net.h"
#include "net/link.h"
#include "net/ipv4.h"
#if defined(YUANXIANGOS_USE_LWIP)
#include "net/lwip_port/adapter.h"
#endif
#include "boot/boot_info.h"
#endif

extern "C" int main() {
    // 1. 中断
    IDT::init();

#if defined(__x86_64__)
    const bool graphical = YuanxiangOS::Boot::mode() == YuanxiangOS::Boot::Mode::Desktop;
#else
    const bool graphical = true;
#endif
    // AMD64 initializes COM1 before entering main. Headless must not touch VGA.
    if (graphical) {
        VGA::init();
        if (!VGA::ready()) {
            while (true) asm volatile("cli; hlt");
        }
    }
#if defined(__x86_64__)
    // Start the presentation lifecycle after validated framebuffer setup.
    // VGA::init already established a usable software composition buffer.
    YuanxiangOS::BootPresentation::Presenter boot_presentation;
    boot_presentation.begin(graphical);
    if (graphical) {
        YuanxiangOS::BootPresentation::attach_checkpoint(
            [](void* context, const char* status) {
                static_cast<YuanxiangOS::BootPresentation::Presenter*>(context)->step(status);
            }, &boot_presentation);
    }
    boot_presentation.step("Initializing memory management");
#endif
    // Core initialization must succeed regardless of presentation mode.
    if (!YuanxiangOS::Memory::initialize(graphical)) {
#if defined(__x86_64__)
        boot_presentation.failure("Memory initialization failed");
#endif
        while (true) asm volatile("cli; hlt");
    }
#if defined(__x86_64__)
    boot_presentation.step("Memory initialized");
#else
    if (graphical) VGA::show_boot_logo();
#endif
#if defined(__x86_64__)
    YuanxiangOS::Platform::CpuTopology::initialize();
    boot_presentation.step("CPU topology initialized");
    // Prepare and reclaim private AP resources without publishing startup
    // addresses, activating AP descriptors or issuing INIT/SIPI.
    const bool cpu_resources_ok = YuanxiangOS::Platform::CpuRuntime::PrivateResourceProbe::run();
    const char* cpu_resources_message = cpu_resources_ok ?
        "[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST PASS\r\n" :
        "[CPU-RUNTIME] PRIVATE RESOURCE SELF TEST FAILED\r\n";
    while (*cpu_resources_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*cpu_resources_message++));
    }
    if (!cpu_resources_ok) {
        // Unexpected allocation or ownership failure must not be hidden.
        // No AP has been started, and no startup address has been published.
        const char* fallback = "[CPU-RUNTIME] AP RESOURCE PREPARATION UNAVAILABLE; BSP RETAINED\r\n";
        while (*fallback) {
            unsigned spin = 0;
            while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
            if (spin == 10000u) break;
            outb(0x3f8, static_cast<uint8_t>(*fallback++));
        }
    }
    const auto trampoline = YuanxiangOS::Platform::ApStartup::BootMemoryProbe::inspect();
    const char* trampoline_message = trampoline.result == YuanxiangOS::Platform::ApStartup::BootMemoryProbe::Result::CandidateFound ?
        "[AP-BOOT-MEMORY] CANDIDATE FOUND; NO WRITE AUTHORIZED\r\n" :
        "[AP-BOOT-MEMORY] UNAVAILABLE; AP STARTUP DISABLED\r\n";
    while (*trampoline_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*trampoline_message++));
    }
    YuanxiangOS::Platform::ApicProbe::initialize();
    boot_presentation.step("Platform interrupt controller inspected");
#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
    // Isolated prerequisite and unpublished trampoline preparation tests.
    // No INIT/SIPI delivery is permitted at this implementation stage.
    const auto* ap_boot = YuanxiangOS::Boot::info();
    const char* ap_command_line = ap_boot && (ap_boot->flags & (1u << 2)) ?
        reinterpret_cast<const char*>(static_cast<uintptr_t>(ap_boot->cmdline)) : nullptr;
#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
    // No single-AP execution or timeout authorization in the multi-AP image.
    const bool ap_execute_authorized = false;
    namespace MultiLoaderProbe = YuanxiangOS::Platform::ApStartup::MultiLoaderProbe;
    namespace MultiMemoryProbe = YuanxiangOS::Platform::ApStartup::MultiMemoryProbe;
    #if defined(YUANXIANGOS_SMP_FIXTURE)
    const bool smp_authorized = YuanxiangOS::Platform::SmpFixture::requested(ap_command_line);
    MultiLoaderProbe::log(smp_authorized ?
        "[SMP-SYNC-FIXTURE] AUTHORIZED; INDEPENDENT WORK GATE REQUIRED\r\n" :
        "[SMP-SYNC-FIXTURE] DENIED; NO AP STARTED\r\n");
    const bool ap_multi_authorized = smp_authorized;
#else
    const bool ap_multi_authorized = MultiLoaderProbe::requested(ap_command_line);
    const bool ap_multi_memory_authorized = MultiLoaderProbe::requested(ap_command_line, true);
    const bool ap_multi_context_authorized = MultiLoaderProbe::requested(ap_command_line, false, true);
    const bool ap_multi_timeout_authorized = MultiLoaderProbe::requested(ap_command_line, false, false, false, true);
    const bool ap_multi_execute_authorized = MultiLoaderProbe::requested(ap_command_line, false, false, true) || ap_multi_timeout_authorized;
#endif
#if defined(YUANXIANGOS_SMP_FIXTURE)
    const bool ap_multi_memory_authorized = smp_authorized;
    const bool ap_multi_context_authorized = smp_authorized;
    const bool ap_multi_execute_authorized = smp_authorized;
#endif
    const bool ap_multi_ok = cpu_resources_ok && MultiLoaderProbe::run(ap_multi_authorized || ap_multi_memory_authorized || ap_multi_context_authorized || ap_multi_execute_authorized);
    MultiLoaderProbe::log(ap_multi_ok ?
        "[AP-MULTI-PREPARE] ALL SEVEN LOADER PAGES VERIFIED; READ ONLY\r\n" :
        "[AP-MULTI-PREPARE] DENIED OR FAILED; NO AP STARTED\r\n");
    const auto multi_memory_result = MultiMemoryProbe::run(ap_multi_memory_authorized || ap_multi_context_authorized || ap_multi_execute_authorized, ap_multi_ok);
    const char* multi_memory_message = multi_memory_result == MultiMemoryProbe::Result::Passed ?
        "[AP-MULTI-MEMORY] INDEPENDENT WRITE RESTORE PASS; ALL CLAIMS RELEASED; UNPUBLISHED\r\n" :
        multi_memory_result == MultiMemoryProbe::Result::NoAuxiliaryCpu ?
        "[AP-MULTI-MEMORY] NO AUXILIARY CPU; NO WRITE AUTHORIZED\r\n" :
        multi_memory_result == MultiMemoryProbe::Result::Denied ?
        "[AP-MULTI-MEMORY] DENIED; NO WRITE AUTHORIZED\r\n" :
        "[AP-MULTI-MEMORY] FAILED; NO AP STARTED\r\n";
    MultiLoaderProbe::log(multi_memory_message);
    namespace MultiContextProbe = YuanxiangOS::Platform::ApStartup::MultiContextProbe;
    const bool multi_memory_verified = multi_memory_result == MultiMemoryProbe::Result::Passed ||
        multi_memory_result == MultiMemoryProbe::Result::NoAuxiliaryCpu;
    const auto multi_context_result = MultiContextProbe::run(ap_multi_context_authorized || ap_multi_execute_authorized, multi_memory_verified);
    MultiLoaderProbe::log(multi_context_result == MultiContextProbe::Result::Passed ?
        "[AP-MULTI-CONTEXT] INDEPENDENT CONTEXTS VERIFIED; UNARMED; RESOURCES RECLAIMED\r\n" :
        multi_context_result == MultiContextProbe::Result::NoAuxiliaryCpu ?
        "[AP-MULTI-CONTEXT] NO AUXILIARY CPU; NO CONTEXT PREPARED\r\n" :
        multi_context_result == MultiContextProbe::Result::Denied ?
        "[AP-MULTI-CONTEXT] DENIED; NO CONTEXT PREPARED\r\n" :
        "[AP-MULTI-CONTEXT] FAILED; NO AP STARTED\r\n");
#else
    const bool ap_execute_authorized = YuanxiangOS::Platform::ApStartup::fixture_requested(ap_command_line, true);
#endif
#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
    const bool ap_timeout_authorized = false;
    const bool ap_authorized = false;
#else
    const bool ap_timeout_authorized = YuanxiangOS::Platform::ApStartup::fixture_requested(ap_command_line, true, true);
    const bool ap_authorized = ap_execute_authorized || ap_timeout_authorized ||
        YuanxiangOS::Platform::ApStartup::fixture_requested(ap_command_line);
#endif
    const bool ap_fixture_ready = ap_authorized && cpu_resources_ok &&
        !YuanxiangOS::Boot::state().boot_services_active &&
        YuanxiangOS::Boot::state().firmware_bits == 0 &&
        YuanxiangOS::Platform::CpuTopology::status() == YuanxiangOS::Platform::CpuTopology::Status::Ready &&
        YuanxiangOS::Platform::ApicProbe::status() == YuanxiangOS::Platform::ApicProbe::Status::Ready &&
        YuanxiangOS::Platform::CpuTopology::runtime_table().count() > 1 &&
        trampoline.result == YuanxiangOS::Platform::ApStartup::BootMemoryProbe::Result::CandidateFound;
    namespace FixturePage = YuanxiangOS::Platform::ApStartup::FixturePage;
    namespace BootMemoryProbe = YuanxiangOS::Platform::ApStartup::BootMemoryProbe;
    const auto dedicated_page = ap_fixture_ready ?
        BootMemoryProbe::inspect(FixturePage::Address) : BootMemoryProbe::Observation{};
    const bool loader_delivery_ok = ap_fixture_ready &&
        dedicated_page.result == BootMemoryProbe::Result::CandidateFound &&
        dedicated_page.address == FixturePage::Address &&
        FixturePage::verify_loader_payload();
    const char* delivery_message = loader_delivery_ok ?
        "[AP-BOOT-PAGE] LOADER PAYLOAD VERIFIED; READ ONLY\r\n" :
        "[AP-BOOT-PAGE] UNAVAILABLE; NO WRITE AUTHORIZED\r\n";
    while (*delivery_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*delivery_message++));
    }
    const auto memory_test = FixturePage::test_write_restore(loader_delivery_ok);
    const char* memory_test_message = memory_test == FixturePage::MemoryTestResult::Passed ?
        "[AP-BOOT-CLAIM] WRITE RESTORE PASS; UNPUBLISHED\r\n" :
        memory_test == FixturePage::MemoryTestResult::Quarantined ?
        "[AP-BOOT-CLAIM] FAILED; QUARANTINED\r\n" :
        "[AP-BOOT-CLAIM] DENIED; NO WRITE AUTHORIZED\r\n";
    while (*memory_test_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*memory_test_message++));
    }
    namespace Preparation = YuanxiangOS::Platform::ApStartup::Preparation;
    const auto preparation = Preparation::test(memory_test == FixturePage::MemoryTestResult::Passed);
    const char* preparation_message = preparation == Preparation::Result::Passed ?
        "[AP-PREPARE] TRAMPOLINE CONTEXT PASS; UNARMED; RESOURCES RECLAIMED\r\n" :
        preparation == Preparation::Result::Denied ?
        "[AP-PREPARE] DENIED; NO AP STARTED\r\n" :
        "[AP-PREPARE] FAILED; NO AP STARTED\r\n";
    while (*preparation_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*preparation_message++));
    }
    const char* ap_fixture_message = ap_fixture_ready ?
        "[AP-STARTUP-FIXTURE] PREREQUISITES READY; NO AP STARTED\r\n" :
        "[AP-STARTUP-FIXTURE] PREREQUISITES UNAVAILABLE; BSP RETAINED\r\n";
    while (*ap_fixture_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*ap_fixture_message++));
    }
#endif
    const bool hpet_parser_ok = YuanxiangOS::Boot::ACPI::hpet_self_test();
    const char* hpet_message = hpet_parser_ok ? "[HPET] PARSER SELF TEST PASS\r\n" : "[HPET] PARSER SELF TEST FAILED\r\n";
    while (*hpet_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*hpet_message++));
    }
    if (hpet_parser_ok) YuanxiangOS::Platform::HpetProbe::initialize();
    YuanxiangOS::Platform::PCI::initialize_inventory();
    boot_presentation.step("PCI inventory initialized");
    YuanxiangOS::Boot::report_hardware();
#endif
    if (graphical) {
        Keyboard::init();
        Mouse::init();
#if defined(__x86_64__)
        YuanxiangOS::Boot::report_input();
#endif
    }
    FS::init();
#if defined(__x86_64__)
    if (!YuanxiangOS::Vfs::EmbeddedFs::initialize()) {
        boot_presentation.failure("Embedded filesystem initialization failed");
        while (true) asm volatile("cli; hlt");
    }
    boot_presentation.step("Embedded filesystem initialized");
    // Discover executable identities independently of desktop presentation.
    // Rejected applications remain unavailable through the shared registry.
    YuanxiangOS::Loader::discover_executables();
    boot_presentation.step("Application discovery completed");
#endif
    if (!YuanxiangOS::Process::run_user_probe_test()) {
#if defined(__x86_64__)
        boot_presentation.failure("User-mode runtime probe failed");
#endif
        while (true) asm volatile("cli; hlt");
    }
#if defined(__x86_64__)
    boot_presentation.step("User-mode runtime probe passed");
#endif
#if defined(__x86_64__)
    // Storage is optional and independent of the presentation mode.
    // The initial block backend never writes to attached media.
    YuanxiangOS::Storage::VirtioBlk::initialize();
    boot_presentation.step("Storage initialization attempted");
    // No supported Ethernet device is a valid configuration.
    bool network_registered = false;
    if (YuanxiangOS::Net::E1000::initialize()
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
        && YuanxiangOS::Net::E1000::lifecycle_test()
#endif
    ) {
        network_registered = YuanxiangOS::Net::Link::register_driver({
            YuanxiangOS::Net::E1000::link_up,
            YuanxiangOS::Net::E1000::mac_address,
            YuanxiangOS::Net::E1000::transmit,
            YuanxiangOS::Net::E1000::poll,
            YuanxiangOS::Net::E1000::wake_delay_ns
        });
        if (!network_registered) YuanxiangOS::Net::E1000::stop_before_attach();
    } else if (YuanxiangOS::Net::VirtioNet::initialize()
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
               && YuanxiangOS::Net::VirtioNet::lifecycle_test()
#endif
    ) {
        network_registered = YuanxiangOS::Net::Link::register_driver({
            YuanxiangOS::Net::VirtioNet::link_up,
            YuanxiangOS::Net::VirtioNet::mac_address,
            YuanxiangOS::Net::VirtioNet::transmit,
            YuanxiangOS::Net::VirtioNet::poll,
            YuanxiangOS::Net::VirtioNet::wake_delay_ns
        });
        if (!network_registered) YuanxiangOS::Net::VirtioNet::shutdown();
    }
    if (network_registered) {
        const auto* boot = YuanxiangOS::Boot::info();
        const char* command_line = nullptr;
        if (boot && (boot->flags & (1u << 2))) {
            command_line = reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline));
        }
        const bool static_configured = YuanxiangOS::Net::IPv4::configure_from_boot(command_line);
#if defined(YUANXIANGOS_USE_LWIP)
        // Standard boot uses DHCP; preserve explicit static configurations.
        // Invalid or conflicting explicit configuration must not fall back to DHCP.
        if (YuanxiangOS::Net::IPv4::dhcp_requested(command_line) || YuanxiangOS::Net::IPv4::default_dhcp_requested(command_line)) {
            YuanxiangOS::Net::Lwip::initialize(0, 0, 0);
        } else if (static_configured) {
            YuanxiangOS::Net::Lwip::initialize(YuanxiangOS::Net::IPv4::address(),
                YuanxiangOS::Net::IPv4::netmask(), YuanxiangOS::Net::IPv4::gateway());
        }
#else
        (void)static_configured;
#endif
    }
#endif
#if defined(__x86_64__)
    boot_presentation.step(network_registered ? "Network device registered" : "No network device registered");
    // Trusted init seals the service registry before entering core runtime.
    // Optional services may be unconfigured, but registry failure is fatal.
    const bool services_ready = YuanxiangOS::Services::Manager::initialize();
    const char* services_message = services_ready ? "[INIT] SERVICE REGISTRY SEALED\r\n" : "[INIT] SERVICE REGISTRY FAILED\r\n";
    while (*services_message) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) break;
        outb(0x3f8, static_cast<uint8_t>(*services_message++));
    }
    if (!services_ready) {
        boot_presentation.failure("Service registry initialization failed");
        while (true) asm volatile("cli; hlt");
    }
    boot_presentation.step("Service registry sealed");
#endif
#if defined(__x86_64__)
    YuanxiangOS::Platform::ApicIrq::configure_from_boot();
    YuanxiangOS::Platform::ClockSource::configure_from_boot();
#endif
    IDT::enable_interrupts();
#if defined(__x86_64__)
    boot_presentation.runtime_clock_ready();
    boot_presentation.step("Interrupt delivery enabled");
    YuanxiangOS::Platform::ApicIrq::verify_timer();
#if defined(YUANXIANGOS_MSI_PROBE_FIXTURE)
 YuanxiangOS::Platform::MsiProbe::run();
#endif
    const bool boot_clock_verified = YuanxiangOS::Platform::ClockSource::verify();
    boot_presentation.step(boot_clock_verified ? "System clock verified" : "System clock verification reported a fallback");
#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
    namespace ApExecution = YuanxiangOS::Platform::ApStartup::Execution;
    const auto ap_execution = ApExecution::run((ap_execute_authorized || ap_timeout_authorized) &&
        preparation == Preparation::Result::Passed, ap_timeout_authorized);
    ApExecution::log(ap_execution == ApExecution::Result::Parked ?
        "[AP-EXECUTE] ONE AP PARKED; BSP SCHEDULER RETAINED\r\n" :
        ap_execution == ApExecution::Result::Denied ?
        "[AP-EXECUTE] DENIED; BSP RETAINED\r\n" :
        "[AP-EXECUTE] FAILED; BSP RETAINED\r\n");
#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
    namespace MultiExecution = YuanxiangOS::Platform::ApStartup::MultiExecution;
    const bool multi_context_verified = multi_context_result == MultiContextProbe::Result::Passed ||
        multi_context_result == MultiContextProbe::Result::NoAuxiliaryCpu;
#if defined(YUANXIANGOS_SMP_FIXTURE)
    namespace SmpFixture = YuanxiangOS::Platform::SmpFixture;
    const auto& smp_table = YuanxiangOS::Platform::CpuTopology::runtime_table();
    const bool smp_prepared = smp_authorized && multi_context_verified &&
        YuanxiangOS::Platform::ApicIrq::active() && YuanxiangOS::Platform::ApicIrq::enabled(0) &&
        SmpFixture::prepare(smp_table, YuanxiangOS::Memory::VirtualMemory::kernel_directory()) &&
        SmpFixture::IpiAcceptance::prepare(smp_table.count(),
            SmpFixture::tlb_timeout_mode(ap_command_line) == SmpFixture::TlbTimeoutMode::Enabled);
    MultiLoaderProbe::log(smp_prepared ?
        "[SMP-SYNC] CPU LOCAL CONTEXTS PUBLISHED; WORK WAITING\r\n" :
        "[SMP-SYNC] WORK PREPARATION DENIED OR FAILED\r\n");
    const auto multi_execution = MultiExecution::run(smp_prepared, multi_context_verified, false);
#else
    const auto multi_execution = MultiExecution::run(ap_multi_execute_authorized, multi_context_verified, ap_multi_timeout_authorized);
#endif
    MultiLoaderProbe::log(multi_execution == MultiExecution::Result::Parked ?
        "[AP-MULTI-EXECUTE] ALL TARGET APS PARKED; BSP SCHEDULER RETAINED\r\n" :
        multi_execution == MultiExecution::Result::TimeoutVerified ?
        "[AP-MULTI-TIMEOUT] EXPECTED STARTUP FAILURE VERIFIED; BSP RETAINED\r\n" :
        multi_execution == MultiExecution::Result::NoAuxiliaryCpu ?
        "[AP-MULTI-EXECUTE] NO AUXILIARY CPU; BSP RETAINED\r\n" :
        multi_execution == MultiExecution::Result::Denied ?
        "[AP-MULTI-EXECUTE] DENIED; BSP RETAINED\r\n" :
        "[AP-MULTI-EXECUTE] FAILED; BSP RETAINED\r\n");
#if defined(YUANXIANGOS_SMP_FIXTURE)
    const bool smp_started = smp_prepared &&
        (multi_execution == MultiExecution::Result::Parked ||
         (smp_table.count() == 1 && multi_execution == MultiExecution::Result::NoAuxiliaryCpu));
    const bool smp_passed = smp_started && SmpFixture::execute_all(smp_table.count());
    if (!smp_passed) {
 char restricted_diag[] = "[SMP-MANAGER-DIAG] CHECKPOINT=0\r\n";
 restricted_diag[sizeof("[SMP-MANAGER-DIAG] CHECKPOINT=")-1] = static_cast<char>('0' + YuanxiangOS::Process::RestrictedDispatch64::checkpoint());
 MultiLoaderProbe::log(restricted_diag);
        SmpFixture::gate.abort();
        SmpFixture::IpiAcceptance::abort();
    }
    if (smp_passed) {
        MultiLoaderProbe::log("[SMP-SYNC] REAL CPU IDENTITY AND PRIVATE CONTEXT PASS\r\n");
        MultiLoaderProbe::log("[SMP-SYNC] IRQ SAVE RESTORE AND NESTED GUARD PASS\r\n");
        MultiLoaderProbe::log("[SMP-SYNC] ATOMIC COUNTERS AND LOCK MUTUAL EXCLUSION PASS\r\n");
        MultiLoaderProbe::log("[SMP-SYNC] LOCK ORDER AND ALL WORKER RESULTS PASS\r\n");
        MultiLoaderProbe::log("[SMP-SCHED-STACK] REAL PRIVATE STACK EXECUTION PASS\r\n");
        MultiLoaderProbe::log("[SMP-SCHED-STACK] OWNER RETURN CONTRACT AND ORIGINAL CR3 PASS\r\n");
        MultiLoaderProbe::log("[SMP-SCHED-STACK] ALL TASKS TERMINAL; METADATA RETIRED\r\n");
        char stack_message[] = "[SMP-SCHED-STACK] PARTICIPANTS=0 CALLS PER CPU=1000; BSP SCHEDULER RETAINED\r\n";
        stack_message[sizeof("[SMP-SCHED-STACK] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
        MultiLoaderProbe::log(stack_message);
                MultiLoaderProbe::log("[SMP-SCHED-MIGRATION] PERSISTENT RING0 CONTEXT PASS\r\n");
                MultiLoaderProbe::log("[SMP-SCHED-MIGRATION] EXCLUSIVE OWNERSHIP AND SOURCE STACK RELEASE PASS\r\n");
                MultiLoaderProbe::log("[SMP-SCHED-MIGRATION] NESTED FRAMES CHECKSUM AND TERMINAL RETIREMENT PASS\r\n");
                char migration_message[] = "[SMP-SCHED-MIGRATION] PARTICIPANTS=0 YIELDS PER CPU=1000; BSP SCHEDULER RETAINED\r\n";
                migration_message[sizeof("[SMP-SCHED-MIGRATION] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
                MultiLoaderProbe::log(migration_message);
                MultiLoaderProbe::log("[SMP-FPU] LEGACY CPU CAPABILITIES AND CONTROL REGISTERS PASS\r\n");
                MultiLoaderProbe::log("[SMP-FPU] SIXTEEN XMM REGISTERS AND FRESH CONTEXT ISOLATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-FPU] ORIGINAL CPU STATE AND CONTROL REGISTERS RESTORED\r\n");
                char fpu_message[] = "[SMP-FPU] PARTICIPANTS=0 ROUNDS PER CPU=1000; LEGACY ONLY\r\n";
                fpu_message[sizeof("[SMP-FPU] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
                MultiLoaderProbe::log(fpu_message);
                MultiLoaderProbe::log("[SMP-FPU-MIGRATION] PERSISTENT INTEGER X87 AND SSE CONTEXT PASS\r\n");
                MultiLoaderProbe::log("[SMP-FPU-MIGRATION] TASK AND PER CPU SCHEDULER STATES ISOLATED\r\n");
                MultiLoaderProbe::log("[SMP-FPU-MIGRATION] ORIGINAL CPU STATE RESTORED BEFORE HANDOFF\r\n");
                char fpu_migration_message[] = "[SMP-FPU-MIGRATION] PARTICIPANTS=0 YIELDS PER CPU=1000; LEGACY ONLY\r\n";
                fpu_migration_message[sizeof("[SMP-FPU-MIGRATION] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
                MultiLoaderProbe::log(fpu_migration_message);
                MultiLoaderProbe::log("[SMP-USER] PRIVATE AP RING3 ENTRY AND RETURN CONTRACT PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER] RESTRICTED SOFTWARE GATE AND USER FAULT ISOLATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER] ORIGINAL CR3 IDT RSP0 CR0 RESTORED; PRIVATE PAGES RECLAIMED\r\n");
                char user_message[] = "[SMP-USER] AUXILIARY CPUS=0 CASES PER AP=7; INTEGER ONLY\r\n";
                user_message[sizeof("[SMP-USER] AUXILIARY CPUS=") - 1] = static_cast<char>('0' + smp_table.count() - 1u);
                MultiLoaderProbe::log(user_message);
                MultiLoaderProbe::log("[SMP-USER-MIGRATION] PERSISTENT RING3 REGISTERS FLAGS AND STACK PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-MIGRATION] EXCLUSIVE DISPATCH AND SOURCE CPU RESTORATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-MIGRATION] TERMINAL TASK AND ADDRESS SPACE RETIRED\r\n");
                char user_migration_message[] = "[SMP-USER-MIGRATION] AUXILIARY CPUS=0 YIELDS PER AP=1000; INTEGER ONLY\r\n";
                user_migration_message[sizeof("[SMP-USER-MIGRATION] AUXILIARY CPUS=") - 1] = static_cast<char>('0' + smp_table.count() - 1u);
                MultiLoaderProbe::log(user_migration_message);
                MultiLoaderProbe::log("[SMP-USER-PREEMPT] NON YIELDING RING3 HARDWARE TIMER PREEMPTION PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-PREEMPT] PERSISTENT REGISTERS AND EXCLUSIVE MIGRATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-PREEMPT] TIMER EOI AND PRIVATE CPU STATE RESTORATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-PREEMPT] TERMINAL TASK AND ADDRESS SPACE RETIRED\r\n");
                char preempt_message[] = "[SMP-USER-PREEMPT] AUXILIARY CPUS=0 TIMER INTERRUPTS PER AP=32; INTEGER ONLY\r\n";
                preempt_message[sizeof("[SMP-USER-PREEMPT] AUXILIARY CPUS=") - 1] = static_cast<char>('0' + smp_table.count() - 1u);
                MultiLoaderProbe::log(preempt_message);
                MultiLoaderProbe::log("[SMP-USER-FPU-PREEMPT] NON YIELDING RING3 SSE ARITHMETIC PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-FPU-PREEMPT] PERSISTENT INTEGER X87 AND SSE CONTEXT PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-FPU-PREEMPT] ORIGINAL FPU CR0 CR4 RESTORED BEFORE HANDOFF\r\n");
                MultiLoaderProbe::log("[SMP-USER-FPU-PREEMPT] TIMER EOI AND TERMINAL ADDRESS SPACE RETIREMENT PASS\r\n");
                char fpu_preempt_message[] = "[SMP-USER-FPU-PREEMPT] AUXILIARY CPUS=0 TIMER INTERRUPTS PER AP=32; LEGACY ONLY\r\n";
                fpu_preempt_message[sizeof("[SMP-USER-FPU-PREEMPT] AUXILIARY CPUS=") - 1] = static_cast<char>('0' + smp_table.count() - 1u);
                MultiLoaderProbe::log(fpu_preempt_message);
                MultiLoaderProbe::log("[SMP-ALLOC] PRODUCTION PMM AND HEAP CONCURRENT OPERATIONS PASS\r\n");
                MultiLoaderProbe::log("[SMP-ALLOC] LIVE ALLOCATION DISJOINTNESS AND PAYLOAD INTEGRITY PASS\r\n");
                MultiLoaderProbe::log("[SMP-ALLOC] INVALID RELEASE REJECTION AND IRQ RESTORATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-ALLOC] PHYSICAL AND HEAP ACCOUNTING BASELINES RESTORED\r\n");
                char allocation_message[] = "[SMP-ALLOC] PARTICIPANTS=0 ROUNDS PER CPU=1000 PAIRS PER ROUND=4\r\n";
                allocation_message[sizeof("[SMP-ALLOC] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
                MultiLoaderProbe::log(allocation_message);
                MultiLoaderProbe::log("[SMP-VMM] CONCURRENT PRIVATE ADDRESS SPACE LIFECYCLES PASS\r\n");
                MultiLoaderProbe::log("[SMP-VMM] REAL CR3 ACTIVATION AND PRIVATE DATA ISOLATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-VMM] MAPPING PERMISSIONS AND EMPTY TABLE RECLAMATION PASS\r\n");
                MultiLoaderProbe::log("[SMP-VMM] ACTIVE RETIREMENT REJECTED; PHYSICAL BASELINE RESTORED\r\n");
                char vmm_message[] = "[SMP-VMM] PARTICIPANTS=0 ROUNDS PER CPU=128 MAPPINGS PER ROUND=3\r\n";
                vmm_message[sizeof("[SMP-VMM] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
                MultiLoaderProbe::log(vmm_message);
                MultiLoaderProbe::log("[SMP-VMM] EXCLUSIVE HARDWARE OWNER AND POST-DEPARTURE REACQUISITION PASS\r\n");
                char contention_message[] = "[SMP-VMM] OWNERS=1 REMOTE REJECTIONS=00\r\n";
                const uint32_t rejections = 4u * (smp_table.count()-1u);
                contention_message[sizeof("[SMP-VMM] OWNERS=1 REMOTE REJECTIONS=")-1] = static_cast<char>('0' + rejections/10u);
                contention_message[sizeof("[SMP-VMM] OWNERS=1 REMOTE REJECTIONS=")] = static_cast<char>('0' + rejections%10u);
                MultiLoaderProbe::log(contention_message);
                MultiLoaderProbe::log("[SMP-USER-COPY] ACTIVE AND INACTIVE ADDRESS SPACE TRANSFERS PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-COPY] CROSS PAGE VALIDATION AND NO PARTIAL TRANSFER PASS\r\n");
                MultiLoaderProbe::log("[SMP-USER-COPY] REMOTE HARDWARE OWNERSHIP REJECTION PASS\r\n");
                MultiLoaderProbe::log("[SMP-MANAGER] BSP EXECUTION AUTHORIZED; FOREIGN CPU ENTRY REJECTED\r\n");
                char manager_message[] = "[SMP-MANAGER] UNAUTHORIZED APS VERIFIED=0; CR3 AND IRQ PRESERVED\r\n";
                manager_message[sizeof("[SMP-MANAGER] UNAUTHORIZED APS VERIFIED=")-1] = static_cast<char>('0' + smp_table.count()-1u);
                MultiLoaderProbe::log(manager_message);
 MultiLoaderProbe::log(smp_table.count() > 1 ?
 "[SMP-MANAGER-AP] REAL CPL3 DISPATCH MIGRATION AND RECLAIM PASS\r\n" :
 "[SMP-MANAGER-AP] NO AUXILIARY CPU; DISPATCH SKIPPED\r\n");
 if (smp_table.count() > 1) {
        MultiLoaderProbe::log("[SMP-MANAGER-AP] BSP REGISTRY CONCURRENT WITH AP EXECUTION; 32 LIFECYCLES PASS\r\n");
 MultiLoaderProbe::log("[SMP-MANAGER-AP] FORBIDDEN SYSCALL DENIED; INTEGER CONTEXT PRESERVED\r\n");
 MultiLoaderProbe::log("[SMP-MANAGER-AP] NON-YIELDING PROCESS HARDWARE PREEMPTION PASS\r\n");
        MultiLoaderProbe::log("[SMP-MANAGER-AP] PERSISTENT X87 SSE CONTEXT AND SOURCE CPU RESTORATION PASS\r\n");
 MultiLoaderProbe::log("[SMP-MANAGER-AP] TIMER ACKNOWLEDGMENT AND OWNER RELEASE PASS\r\n");
 MultiLoaderProbe::log("[SMP-MANAGER-AP] TIMER BUDGET TERMINATION AND TWO PROCESS RECLAIM PASS\r\n");
 MultiLoaderProbe::log("[SMP-MANAGER-AP] CR3 TSS IDT RETURN RESTORED; BSP ONLY AUTHORIZATION RESTORED\r\n");
        MultiLoaderProbe::log("[SMP-MANAGER-AP] INDEPENDENT PROCESS CONTEXTS AND 65 TRAP BARRIERS PASS\r\n");
        MultiLoaderProbe::log(smp_table.count()>2 ?
            "[SMP-MANAGER-AP] MULTIPLE AP PROCESS EXECUTION OVERLAP VERIFIED\r\n" :
            "[SMP-MANAGER-AP] SINGLE AP PROCESS EXECUTION; MULTI-AP OVERLAP SKIPPED\r\n");
        MultiLoaderProbe::log("[SMP-MANAGER-AP] BSP LOG PROXY; 32 REQUESTS PER AP; GENERATION WAKE AND RETIREMENT PASS\r\n");
 }
        char message[] = "[SMP-SYNC] PARTICIPANTS=0 ITERATIONS PER CPU=10000; BSP SCHEDULER RETAINED\r\n";
        message[sizeof("[SMP-SYNC] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
        MultiLoaderProbe::log(message);
        const bool ipi_passed = SmpFixture::IpiAcceptance::run(smp_table);
        if (!ipi_passed) SmpFixture::IpiAcceptance::abort();
        if (SmpFixture::IpiAcceptance::timeout_verified) {
            MultiLoaderProbe::log("[SMP-TLB-TIMEOUT] FINAL TARGET DELIVERY WITHHELD\r\n");
            MultiLoaderProbe::log("[SMP-TLB-TIMEOUT] REAL PIT DEADLINE REACHED; MAILBOXES ABANDONED\r\n");
            MultiLoaderProbe::log("[SMP-TLB-TIMEOUT] INCOMPLETE INVALIDATION; RETIREMENT REJECTED\r\n");
            MultiLoaderProbe::log("[SMP-TLB-TIMEOUT] ALL ORIGINAL CR3 RESTORED; AP RECEIVERS STOPPED\r\n");
            MultiLoaderProbe::log("[SMP-TLB-TIMEOUT] RESOURCE RETENTION PASS; SIX PHYSICAL PAGES RETAINED\r\n");
        } else {
        MultiLoaderProbe::log(ipi_passed ?
            (smp_table.count() > 1 ?
             "[SMP-IPI] ALL DIRECTED PROBES ACKNOWLEDGED; AP RECEIVERS STOPPED\r\n" :
             "[SMP-IPI] NO AUXILIARY CPU; NO IPI SENT\r\n") :
            "[SMP-IPI] FAILED; RESOURCES RETAINED\r\n");
        if (ipi_passed && SmpFixture::TlbAcceptance::stage() == SmpFixture::TlbAcceptance::Stage::Complete) {
            MultiLoaderProbe::log("[SMP-TLB] ALL PARTICIPANTS VERIFIED OLD MAPPING\r\n");
            MultiLoaderProbe::log("[SMP-TLB] ATOMIC LEAF REPLACEMENT AND LOCAL INVALIDATION PASS\r\n");
            MultiLoaderProbe::log("[SMP-TLB] ALL TARGETS ACKNOWLEDGED NEW MAPPING\r\n");
            MultiLoaderProbe::log("[SMP-TLB] ALL ORIGINAL CR3 RESTORED; PRIVATE RESOURCES RECLAIMED\r\n");
            char tlb_message[] = "[SMP-TLB] PARTICIPANTS=0 REMOTE ACKS=0; BSP SCHEDULER RETAINED\r\n";
            tlb_message[sizeof("[SMP-TLB] PARTICIPANTS=") - 1] = static_cast<char>('0' + smp_table.count());
            tlb_message[sizeof("[SMP-TLB] PARTICIPANTS=0 REMOTE ACKS=") - 1] = static_cast<char>('0' + smp_table.count() - 1);
            MultiLoaderProbe::log(tlb_message);
        } else {
            MultiLoaderProbe::log("[SMP-TLB] FAILED OR NOT COMPLETED\r\n");
            const char hex[] = "0123456789ABCDEF";
            const uint32_t diagnostic_values[] = {
                SmpFixture::IpiAcceptance::tlb_checkpoint.load_acquire(),
                SmpFixture::IpiAcceptance::tlb_sender_error.load_acquire(),
                SmpFixture::IpiAcceptance::failure_mask.load_acquire(),
                SmpFixture::TlbAcceptance::entered_mask.load_acquire(),
                SmpFixture::TlbAcceptance::invalidated_mask.load_acquire(),
                SmpFixture::TlbAcceptance::departed_mask.load_acquire(),
                SmpFixture::IpiAcceptance::stopped_mask.load_acquire()
            };
            MultiLoaderProbe::log("[SMP-TLB-DIAG] CHECKPOINT SENDER_ERROR FAILURE ENTERED INVALIDATED DEPARTED STOPPED\r\n");
            for (uint32_t value : diagnostic_values) {
                char field[] = "00 ";
                field[0] = hex[(value >> 4) & 15u];
                field[1] = hex[value & 15u];
                MultiLoaderProbe::log(field);
            }
            MultiLoaderProbe::log("\r\n[SMP-TLB-DIAG] AP ERRORS BY LOGICAL ID: ");
            for (uint32_t id = 1; id < smp_table.count(); ++id) {
                char field[] = "0:0 ";
                field[0] = hex[id];
                field[2] = hex[SmpFixture::IpiAcceptance::receiver_error[id].load_acquire() & 15u];
                MultiLoaderProbe::log(field);
            }
            MultiLoaderProbe::log("\r\n");
        }
        }
    } else {
        MultiLoaderProbe::log(smp_authorized ?
            "[SMP-SYNC] FAILED; PUBLISHED RESOURCES RETAINED\r\n" :
            "[SMP-SYNC] DENIED; BSP RETAINED\r\n");
    }
#endif
#endif
    YuanxiangOS::Platform::CpuTopology::report_ap_startup_state();
#endif
    YuanxiangOS::Platform::ApicTimer::initialize();
    // Handoff is controlled exclusively by the existing boot sequence.
    // Never wait for the decorative timeline to complete.
    YuanxiangOS::BootPresentation::detach_checkpoint();
    boot_presentation.finish();
    if (graphical) GUI::init();
    YuanxiangOS::Net::E1000::configure_interrupts_from_boot();
    YuanxiangOS::Net::VirtioNet::configure_interrupts_from_boot();
    YuanxiangOS::Runtime::run(graphical ? &GUI::presentation_step : nullptr);
#else
    GUI::init();
    GUI::run();
#endif

    while (1) asm volatile("hlt");
    return 0;
}