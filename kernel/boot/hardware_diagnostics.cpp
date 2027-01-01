#include "../net/ssh_config.h"
#include "../net/sdhci_mmio.h"
#include "../net/sdhci_init.h"
#include "acpi_resources.h"
#include "boot_info.h"
#include "acpi_memory.h"
#include "acpi_tables.h"
#include "acpi_power_capabilities.h"
#include "../net/sdio_cis.h"
#include "../net/sdio_bus.h"
#include "../net/sdhci_command.h"
#include "../net/sdio.h"
#include "../net/sdhci.h"
#include "hardware_diagnostics.h"
#include "../platform/pci.h"
#include "../port.h"
#include "../mouse.h"

namespace YuanxiangOS {
namespace Boot {
namespace {
void text(const char* s) {
    while (*s) {
        for (unsigned i = 0; i < 10000u; ++i) {
            if (inb(0x3FD) & 0x20u) {
                outb(0x3F8, static_cast<uint8_t>(*s));
                break;
            }
        }
        ++s;
    }
}
void hex(uint32_t value) {
    const char* digits = "0123456789ABCDEF";
    char buffer[11] = {'0','x'};
    for (unsigned i=0; i<8; ++i) buffer[i+2] = digits[(value >> (28u-i*4u)) & 15u];
    buffer[10] = 0;
    text(buffer);
}
}

void report_hardware() {
    using namespace Platform;
    PCIDevice devices[64];
    const uint32_t count = PCI::find_class_devices(0x0C, devices, 64);
    uint32_t usb_count = 0;
    uint32_t xhci_count = 0;
    for (uint32_t i=0; i<count; ++i) {
        const auto& d = devices[i];
        if (d.subclass != 0x03) continue;
        ++usb_count;
        const uint8_t interface = PCI::read8(d,0x09);
        text("[HW] USB controller ");
        switch (interface) {
            case 0x00: text("UHCI"); break;
            case 0x10: text("OHCI"); break;
            case 0x20: text("EHCI"); break;
            case 0x30: text("xHCI"); ++xhci_count; break;
            default: text("unknown"); break;
        }
        text(" vendor="); hex(d.vendor);
        text(" device="); hex(d.device);
        text(" bus="); hex(d.bus);
        text(" slot="); hex(d.slot);
        text(" function="); hex(d.function);
        text("\r\n");
    }
    text("[HW] USB controllers detected="); hex(usb_count);
    text(" xHCI="); hex(xhci_count);
    text("\r\n");
    if (count == 64) text("[HW] PCI diagnostic capacity reached\r\n");
    if (usb_count) text("[HW] Native USB host/HID drivers not implemented; firmware USB boot does not imply runtime USB support\r\n");

    const uint32_t net_count = PCI::find_class_devices(0x02, devices, 64);
    for (uint32_t i = 0; i < net_count; ++i) {
        const auto& d = devices[i];
        text("[HW] PCI network vendor="); hex(d.vendor);
        text(" device="); hex(d.device);
        text(" subclass="); hex(d.subclass);
        text(" bus="); hex(d.bus);
        text(" slot="); hex(d.slot);
        text(" function="); hex(d.function);
        text("\r\n");
    }

    // PCI class 08, subclass 05: SD host controllers. Enumeration alone
    // does not establish that a controller or its SDIO device is supported.
    const uint32_t system_count = PCI::find_class_devices(0x08, devices, 64);
    uint32_t sd_count = 0;
    for (uint32_t i = 0; i < system_count; ++i) {
        const auto& d = devices[i];
        if (d.subclass != 0x05) continue;
        ++sd_count;
        text("[HW] SD host controller vendor="); hex(d.vendor);
        text(" device="); hex(d.device);
        text(" interface="); hex(PCI::read8(d, 0x09));
        text(" bus="); hex(d.bus);
        text(" slot="); hex(d.slot);
        text(" function="); hex(d.function);
        text(" BAR0="); hex(PCI::read32(d, 0x10));
        text("\r\n");
    }
    text(Net::SDIO::self_test() ? "[SDIO] COMMAND ENCODING SELF TEST PASS\r\n" : "[SDIO] COMMAND ENCODING SELF TEST FAIL\r\n");
    text(Net::SDHCI::command_engine_self_test() ? "[SDHCI] COMMAND ENGINE SELF TEST PASS\r\n" : "[SDHCI] COMMAND ENGINE SELF TEST FAIL\r\n");
    text(Net::SDIO::bus_self_test() ? "[SDIO] BUS ENUMERATION SELF TEST PASS\r\n" : "[SDIO] BUS ENUMERATION SELF TEST FAIL\r\n");
    text(Net::SDHCI::pio_self_test() ? "[SDHCI] CMD53 PIO SELF TEST PASS\r\n" : "[SDHCI] CMD53 PIO SELF TEST FAIL\r\n");
    text(Net::SDIO::cis_self_test() ? "[SDIO] CIS IDENTITY SELF TEST PASS\r\n" : "[SDIO] CIS IDENTITY SELF TEST FAIL\r\n");
    text(Boot::ACPI::self_test() ? "[ACPI] TABLE DISCOVERY SELF TEST PASS\r\n" : "[ACPI] TABLE DISCOVERY SELF TEST FAIL\r\n");
    text(Boot::ACPI::memory_self_test() ? "[ACPI] MEMORY RANGE SELF TEST PASS\r\n" : "[ACPI] MEMORY RANGE SELF TEST FAIL\r\n");
    text(Boot::ACPI::resource_self_test() ? "[ACPI] RESOURCE TEMPLATE SELF TEST PASS\r\n" : "[ACPI] RESOURCE TEMPLATE SELF TEST FAIL\r\n");
    uint32_t rsdp_bytes = 0;
    const uint8_t* rsdp = Boot::acpi_rsdp(rsdp_bytes);
    const auto* boot_info = Boot::info();
    if (rsdp && boot_info) {
        Boot::ACPI::Table root = {}, fadt = {}, dsdt = {}, ssdt = {};
        void* context = const_cast<MultibootInfo*>(boot_info);
        if (Boot::ACPI::find_root(rsdp, rsdp_bytes, Boot::ACPI::read_firmware, context, root)) {
            text("[ACPI] FIRMWARE ROOT VALIDATED\r\n");
            if (Boot::ACPI::find_table(root, Boot::ACPI::read_firmware, context, "FACP", 0, fadt)) {
                text("[ACPI] FIRMWARE FADT VALIDATED\r\n");
                Boot::ACPI::PowerCapabilities power{};
                if (Boot::ACPI::discover_power(fadt, Boot::ACPI::read_firmware, context, power)) {
                    text("[ACPI-POWER] FADT METADATA VALIDATED\r\n");
                    text("[ACPI-POWER] hardware_reduced="); hex(power.hardware_reduced);
                    text(" low_power_s0="); hex(power.low_power_s0_idle);
                    text(" processor_c1="); hex(power.processor_c1); text("\r\n");
                    text("[ACPI-POWER] c2_latency_us="); hex(power.c2_latency_us);
                    text(" c3_latency_us="); hex(power.c3_latency_us); text("\r\n");
                } else {
                    text("[ACPI-POWER] FADT METADATA UNAVAILABLE\r\n");
                }
                text("[ACPI-POWER] DISCOVERY ONLY; AML AND POWER CONTROL DISABLED\r\n");
                if (Boot::ACPI::find_dsdt(fadt, Boot::ACPI::read_firmware, context, dsdt)) {
                    text("[ACPI] FIRMWARE DSDT VALIDATED\r\n");
                } else {
                    text("[ACPI] DSDT unavailable or outside permitted firmware memory\r\n");
                }
            }
            unsigned count = 0;
            while (count < 32 && Boot::ACPI::find_table(root, Boot::ACPI::read_firmware, context, "SSDT", count, ssdt)) ++count;
            if (count) text("[ACPI] FIRMWARE SSDT VALIDATED\r\n");
            text("[ACPI] FIRMWARE DISCOVERY COMPLETE\r\n");
        } else {
            text("[ACPI] Root unavailable or outside permitted firmware memory\r\n");
            text("[ACPI] RSDP RAW ");
            for (uint32_t i = 0; i < rsdp_bytes && i < 36; ++i) {
                const char digits[] = "0123456789ABCDEF";
                char hex[4] = {digits[rsdp[i] >> 4], digits[rsdp[i] & 15], ' ', 0};
                text(hex);
            }
            text("\r\n");
            const auto* map = reinterpret_cast<const MultibootMemoryMapEntry*>(static_cast<uintptr_t>(boot_info->mmap_addr));
            if (map && boot_info->mmap_length <= 514u * sizeof(MultibootMemoryMapEntry)) {
                uint32_t offset = 0;
                while (offset < boot_info->mmap_length) {
                    const uint32_t remaining = boot_info->mmap_length - offset;
                    if (remaining < sizeof(MultibootMemoryMapEntry)) break;
                    const auto* entry = reinterpret_cast<const MultibootMemoryMapEntry*>(reinterpret_cast<uintptr_t>(map) + offset);
                    if (entry->size < 20 || entry->size > remaining - 4) break;
                    text("[ACPI] MAP ");
                    const uint64_t fields[] = {entry->address, entry->length, entry->type};
                    for (uint64_t field : fields) {
                        char hex[18] = {};
                        const char digits[] = "0123456789ABCDEF";
                        for (unsigned n = 0; n < 16; ++n) hex[n] = digits[(field >> (60u - n * 4u)) & 15u];
                        hex[16] = ' ';
                        text(hex);
                    }
                    text("\r\n");
                    offset += entry->size + 4;
                }
            }
        }
    } else {
        text("[ACPI] Firmware RSDP unavailable\r\n");
    }
    text(Net::SDHCI::initialization_self_test() ? "[SDHCI] HOST INITIALIZATION SELF TEST PASS\r\n" : "[SDHCI] HOST INITIALIZATION SELF TEST FAIL\r\n");
    text(Net::SDHCI::mmio_self_test() ? "[SDHCI] MMIO GUARD SELF TEST PASS\r\n" : "[SDHCI] MMIO GUARD SELF TEST FAIL\r\n");
    text(Net::SSHConfig::self_test() ? "[SSH-CONFIG] OWNERSHIP ONE-SHOT WIPE PASS\r\n" : "[SSH-CONFIG] OWNERSHIP ONE-SHOT WIPE FAIL\r\n");
    Net::SDHCI::HostInfo host = {};
    if (Net::SDHCI::discover(host)) {
        text("[SDHCI] MMIO READY base="); hex(static_cast<uint32_t>(host.registers));
        text(" version="); hex(host.version);
        text(" capabilities="); hex(host.capabilities);
        text(" present_state="); hex(host.present_state);
        text("\r\n");
    } else {
        text("[SDHCI] No accessible PCI host\r\n");
    }
    text("[HW] PCI SD host controllers detected="); hex(sd_count);
    text("\r\n");
    text("[HW] ACPI-enumerated SDIO devices and native Wi-Fi are not yet supported\r\n");
}

void report_input() {
    text("[HW] PS/2 mouse sample rate="); hex(Mouse::sample_rate()); text("\r\n");
    if (!Mouse::sample_rate()) text("[HW] PS/2 mouse unavailable; continuing desktop startup\r\n");
}
}
}
