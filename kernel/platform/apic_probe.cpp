#include "apic_probe.h"
#include "cpu_topology.h"
#include "../memory/device_mmio.h"
#include "../arch/x86/interrupt_state.h"
#include "../port.h"

namespace YuanxiangOS::Platform::ApicProbe {
namespace {
constexpr uint32_t ApicBaseMsr = 0x1bu;
constexpr uint64_t ApicBaseBsp = 1ULL << 8;
constexpr uint64_t ApicBaseX2 = 1ULL << 10;
constexpr uint64_t ApicBaseEnable = 1ULL << 11;
constexpr uint32_t LocalId = 0x20;
constexpr uint32_t LocalVersion = 0x30;
constexpr uint32_t LocalSpuriousVector = 0xf0;
constexpr uint32_t IoSelector = 0x00;
constexpr uint32_t IoWindow = 0x10;

Status current_status = Status::Uninitialized;
LocalApicInfo local_info{};
IoApicRange ranges[Boot::ACPI::MaxIoControllers]{};
uint32_t range_count = 0;

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

void hex(uint64_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char text[19] = {'0','x'};
    for (unsigned i = 0; i < 16; ++i) text[i + 2] = digits[(value >> (60u - i * 4u)) & 15u];
    log(text);
}

void decimal(uint32_t value) {
    char text[11]{};
    unsigned pos = 10;
    do { text[--pos] = char('0' + value % 10u); value /= 10u; } while (value);
    log(text + pos);
}

uint64_t read_msr(uint32_t index) {
    uint32_t low = 0, high = 0;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(index));
    return uint64_t(low) | (uint64_t(high) << 32);
}

uint32_t read_mmio(uintptr_t base, uint32_t offset) {
    return *reinterpret_cast<const volatile uint32_t*>(base + offset);
}

// IOAPIC indirect register reads require a selector write. Preserve its
// previous value and exclude local interrupts. No routing register is written.
uint32_t read_ioapic(uintptr_t base, uint8_t index) {
    const auto flags = X86::save_and_disable_interrupts();
    auto* selector = reinterpret_cast<volatile uint32_t*>(base + IoSelector);
    const uint32_t previous = *selector;
    *selector = index;
    asm volatile("" ::: "memory");
    const uint32_t result = read_mmio(base, IoWindow);
    *selector = previous & 0xffu;
    X86::restore_interrupts(flags);
    return result;
}

bool safe_controller_page(uint64_t address) {
    if (!address || (address & 0xfffULL) || address >= 0x100000000ULL) return false;
    if (!Memory::validate_device_mmio(address, Memory::PageSize)) return false;
    const auto root = Memory::VirtualMemory::kernel_directory();
    if (!root || Memory::VirtualMemory::active_directory() != root) return false;
    const auto mapping = Memory::VirtualMemory::translate(root, static_cast<uintptr_t>(address));
    return mapping.present && mapping.writable && !mapping.user && mapping.physical == address;
}

bool fail(Status reason, const char* message) {
    current_status = reason;
    local_info = {};
    range_count = 0;
    for (auto& range : ranges) range = {};
    log(message);
    log("[APIC-PROBE] PIC/PIT RETAINED\r\n");
    return false;
}
}

bool initialize() {
    if (current_status != Status::Uninitialized) return current_status == Status::Ready;
    const auto* topology = CpuTopology::interrupt_topology();
    if (!topology) return fail(Status::TopologyUnavailable, "[APIC-PROBE] TOPOLOGY UNAVAILABLE\r\n");
    const auto& cpu = CpuTopology::features();
    if (!cpu.apic || !cpu.msr || cpu.physical_address_bits < 32 || cpu.physical_address_bits > 52)
        return fail(Status::UnsupportedCpu, "[APIC-PROBE] CPU CAPABILITY REJECTED\r\n");
    const uint64_t base_msr = read_msr(ApicBaseMsr);
    const uint64_t address_mask = ((1ULL << cpu.physical_address_bits) - 1ULL) & ~0xfffULL;
    const uint64_t physical_address = base_msr & address_mask;
    // Support discovery in the current xAPIC mode only. Never change MSR mode.
    if (!(base_msr & ApicBaseBsp) || !(base_msr & ApicBaseEnable) || (base_msr & ApicBaseX2))
        return fail(Status::UnsupportedApicMode, "[APIC-PROBE] XAPIC MODE UNAVAILABLE\r\n");
    if (physical_address != topology->local_apic_address || cpu.bsp_apic_id > 255)
        return fail(Status::IdentityMismatch, "[APIC-PROBE] LOCAL APIC ADDRESS OR ID MISMATCH\r\n");
    if (!safe_controller_page(physical_address))
        return fail(Status::UnsafeMapping, "[APIC-PROBE] LOCAL APIC MMIO REJECTED\r\n");
    if (!topology->io_controller_count || topology->io_controller_count > Boot::ACPI::MaxIoControllers)
        return fail(Status::InvalidController, "[APIC-PROBE] IOAPIC COUNT REJECTED\r\n");
    // Validate every declared controller mapping before dereferencing any one.
    for (uint32_t i = 0; i < topology->io_controller_count; ++i) {
        const auto& io = topology->io_controllers[i];
        if (io.address == physical_address || !safe_controller_page(io.address))
            return fail(Status::UnsafeMapping, "[APIC-PROBE] IOAPIC MMIO REJECTED\r\n");
    }
    const uintptr_t base = static_cast<uintptr_t>(physical_address);
    const uint32_t id_register = read_mmio(base, LocalId);
    const uint32_t version_register = read_mmio(base, LocalVersion);
    const uint32_t svr = read_mmio(base, LocalSpuriousVector);
    const uint32_t id = id_register >> 24;
    const uint8_t version = static_cast<uint8_t>(version_register);
    if (id_register == UINT32_MAX || version_register == UINT32_MAX || svr == UINT32_MAX ||
        id != cpu.bsp_apic_id || version < 0x10u || version == 0xffu)
        return fail(Status::IdentityMismatch, "[APIC-PROBE] LOCAL APIC REGISTERS REJECTED\r\n");
    local_info = {physical_address, id, version, static_cast<uint8_t>(version_register >> 16), true, (svr & 0x100u) != 0};
    for (uint32_t i = 0; i < topology->io_controller_count; ++i) {
        const auto& firmware = topology->io_controllers[i];
        const uintptr_t io_base = static_cast<uintptr_t>(firmware.address);
        const uint32_t io_id_register = read_ioapic(io_base, 0);
        const uint32_t io_version_register = read_ioapic(io_base, 1);
        const uint8_t io_id = static_cast<uint8_t>((io_id_register >> 24) & 0x0fu);
        const uint8_t io_version = static_cast<uint8_t>(io_version_register);
        const uint32_t pins = ((io_version_register >> 16) & 0xffu) + 1u;
        if (io_id_register == UINT32_MAX || io_version_register == UINT32_MAX || io_id != firmware.apic_id)
            return fail(Status::IdentityMismatch, "[APIC-PROBE] IOAPIC ID MISMATCH\r\n");
        ranges[range_count++] = {io_id, firmware.address, firmware.gsi_base, pins, io_version};
    }
    if (!validate_ioapic_ranges(ranges, range_count))
        return fail(Status::InvalidController, "[APIC-PROBE] IOAPIC RANGE REJECTED\r\n");
    // Only routes needed by the current timer and input drivers are required.
    // IRQ2 remains the legacy PIC cascade and must not be configured as ISA input.
    constexpr uint8_t required_irqs[] = {0, 1, 12};
    ApicRoute routes[3]{};
    for (unsigned i = 0; i < 3; ++i) {
        if (!resolve_apic_route(*topology, ranges, range_count, required_irqs[i], routes[i]))
            return fail(Status::InvalidRouting, "[APIC-PROBE] REQUIRED ISA ROUTE UNAVAILABLE\r\n");
        for (unsigned j = 0; j < i; ++j)
            if (routes[i].gsi == routes[j].gsi)
                return fail(Status::InvalidRouting, "[APIC-PROBE] REQUIRED ISA ROUTE CONFLICT\r\n");
    }
    current_status = Status::Ready;
    log("[APIC-PROBE] LOCAL APIC ID="); decimal(id);
    log(" VERSION="); hex(version);
    log(" MAX LVT="); decimal(local_info.maximum_lvt); log("\r\n");
    log(local_info.software_enabled ? "[APIC-PROBE] LOCAL SOFTWARE ENABLE OBSERVED\r\n" : "[APIC-PROBE] LOCAL SOFTWARE DISABLE OBSERVED\r\n");
    for (uint32_t i = 0; i < range_count; ++i) {
        const auto& io = ranges[i];
        log("[APIC-PROBE] IOAPIC ID="); decimal(io.id);
        log(" VERSION="); hex(io.version);
        log(" GSI BASE="); decimal(io.gsi_base);
        log(" PINS="); decimal(io.redirection_count); log("\r\n");
    }
    for (unsigned i = 0; i < 3; ++i) {
        log("[APIC-PROBE] ISA IRQ="); decimal(required_irqs[i]);
        log(" GSI="); decimal(routes[i].gsi);
        log(" PIN="); decimal(routes[i].pin); log("\r\n");
    }
    log("[APIC-PROBE] PIC/PIT RETAINED\r\n");
    log("[APIC-PROBE] CONTROLLER DISCOVERY READY\r\n");
    return true;
}

Status status() { return current_status; }
const LocalApicInfo* local() { return current_status == Status::Ready ? &local_info : nullptr; }
uint32_t io_controller_count() { return current_status == Status::Ready ? range_count : 0; }
const IoApicRange* io_controller(uint32_t index) {
    return current_status == Status::Ready && index < range_count ? &ranges[index] : nullptr;
}

bool resolve_legacy_irq(uint8_t irq, ApicRoute& route) {
    route = {};
    const auto* topology = CpuTopology::interrupt_topology();
    return current_status == Status::Ready && topology && irq != 2 &&
           resolve_apic_route(*topology, ranges, range_count, irq, route);
}

}
