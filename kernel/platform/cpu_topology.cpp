#include "cpu_topology.h"
#include "cpu_power_capabilities.h"
#include "../boot/boot_info.h"
#include "../boot/acpi_memory.h"
#include "../port.h"

namespace YuanxiangOS::Platform::CpuTopology {
namespace {
Status current_status = Status::Uninitialized;
CpuFeatures cpu_features{};
Boot::ACPI::InterruptTopology topology{};
CpuRuntime::Table runtime_cpus{};

struct CpuidResult { uint32_t a, b, c, d; };
CpuidResult cpuid(uint32_t leaf, uint32_t subleaf = 0) {
    CpuidResult result{leaf, 0, subleaf, 0};
    asm volatile("cpuid" : "+a"(result.a), "=b"(result.b), "+c"(result.c), "=d"(result.d));
    return result;
}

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

CpuPower::Registers read_power_cpuid(uint32_t leaf, uint32_t subleaf) {
    const auto r = cpuid(leaf, subleaf);
    return {r.a, r.b, r.c, r.d};
}

void collect_features() {
    const auto power = CpuPower::discover(read_power_cpuid);
    log("[CPU-POWER] CPUID CAPABILITIES DISCOVERED\r\n");
    log("[CPU-POWER] vendor="); decimal(static_cast<uint32_t>(power.vendor));
    log(" hypervisor="); decimal(power.hypervisor);
    log(" monitor="); decimal(power.monitor);
    log(" mwait_extensions="); decimal(power.mwait_extensions); log("\r\n");
    log("[CPU-POWER] Intel DTS="); decimal(power.digital_thermal_sensor);
    log(" package_thermal="); decimal(power.package_thermal_sensor);
    log(" speedstep="); decimal(power.enhanced_speedstep);
    log(" turbo="); decimal(power.turbo);
    log(" HWP="); decimal(power.hardware_pstates);
    log(" APERF_MPERF="); decimal(power.aperf_mperf); log("\r\n");
    log("[CPU-POWER] AMD temperature="); decimal(power.amd_temperature_sensor);
    log(" hardware_pstates="); decimal(power.amd_hardware_pstates);
    log(" boost="); decimal(power.amd_core_performance_boost);
    log(" CPPC="); decimal(power.amd_cppc); log("\r\n");
    log("[CPU-POWER] MWAIT substates=");
    for (unsigned i=0;i<8;++i) {
        decimal(power.idle_substates[i]);
        log(i==7 ? "\r\n" : ",");
    }
    log("[CPU-POWER] DISCOVERY ONLY; HLT RETAINED; POWER REGISTER ACCESS DISABLED\r\n");
    const uint32_t basic_max = cpuid(0).a;
    const uint32_t extended_max = cpuid(0x80000000u).a;
    if (basic_max >= 1) {
        const auto result = cpuid(1);
        cpu_features.apic = (result.d & (1u << 9)) != 0;
        cpu_features.msr = (result.d & (1u << 5)) != 0;
        cpu_features.tsc = (result.d & (1u << 4)) != 0;
        cpu_features.x2apic = (result.c & (1u << 21)) != 0;
        cpu_features.bsp_apic_id = result.b >> 24;
    }
    // Prefer an architectural topology leaf carrying the full x2APIC ID.
    bool full_id = false;
    if (basic_max >= 0x1fu) {
        const auto result = cpuid(0x1fu, 0);
        if ((result.b & 0xffffu) && ((result.c >> 8) & 0xffu)) {
            cpu_features.bsp_apic_id = result.d;
            full_id = true;
        }
    }
    if (!full_id && basic_max >= 0x0bu) {
        const auto result = cpuid(0x0bu, 0);
        if ((result.b & 0xffffu) && ((result.c >> 8) & 0xffu)) cpu_features.bsp_apic_id = result.d;
    }
    if (extended_max >= 0x80000007u) cpu_features.invariant_tsc = (cpuid(0x80000007u).d & (1u << 8)) != 0;
    cpu_features.physical_address_bits = extended_max >= 0x80000008u ? uint8_t(cpuid(0x80000008u).a & 0xffu) : 36;
    log("[CPU-TOPOLOGY] CPUID BSP APIC ID="); hex(cpu_features.bsp_apic_id); log("\r\n");
    log(cpu_features.apic ? "[CPU-TOPOLOGY] APIC SUPPORTED\r\n" : "[CPU-TOPOLOGY] APIC UNSUPPORTED\r\n");
    log(cpu_features.x2apic ? "[CPU-TOPOLOGY] X2APIC SUPPORTED\r\n" : "[CPU-TOPOLOGY] X2APIC UNSUPPORTED\r\n");
    log(cpu_features.invariant_tsc ? "[CPU-TOPOLOGY] INVARIANT TSC SUPPORTED\r\n" : "[CPU-TOPOLOGY] INVARIANT TSC NOT REPORTED\r\n");
}

bool fail(Status reason, const char* message) {
    topology = {};
    current_status = reason;
    // Missing or rejected firmware topology must retain only the BSP.
    if (!runtime_cpus.initialized()) {
        runtime_cpus.initialize(cpu_features.bsp_apic_id, nullptr);
    }
    log("[CPU-RUNTIME] BSP ONLY FALLBACK\r\n");
    log(message);
    log("[CPU-TOPOLOGY] RUNNING CPUS=1\r\n");
    log("[CPU-TOPOLOGY] PIC/PIT RETAINED\r\n");
    return false;
}
}

bool initialize() {
    if (current_status != Status::Uninitialized) return current_status == Status::Ready;
    collect_features();
    uint32_t rsdp_bytes = 0;
    const auto* rsdp = Boot::acpi_rsdp(rsdp_bytes);
    const auto* info = Boot::info();
    Boot::ACPI::Table root{}, madt{};
    void* context = const_cast<MultibootInfo*>(info);
    if (!rsdp || !info || !Boot::ACPI::find_root(rsdp, rsdp_bytes, Boot::ACPI::read_firmware, context, root))
        return fail(Status::AcpiUnavailable, "[CPU-TOPOLOGY] ACPI ROOT UNAVAILABLE\r\n");
    if (!Boot::ACPI::find_table(root, Boot::ACPI::read_firmware, context, "APIC", 0, madt))
        return fail(Status::MadtUnavailable, "[CPU-TOPOLOGY] MADT UNAVAILABLE\r\n");
    Boot::ACPI::Table duplicate{};
    if (Boot::ACPI::find_table(root, Boot::ACPI::read_firmware, context, "APIC", 1, duplicate) ||
        !Boot::ACPI::parse_madt(madt, Boot::ACPI::read_firmware, context, topology))
        return fail(Status::InvalidMadt, "[CPU-TOPOLOGY] MADT REJECTED\r\n");
    bool bsp_found = false;
    for (uint32_t i = 0; i < topology.cpu_count; ++i) {
        const auto& cpu = topology.cpus[i];
        if (cpu.enabled && cpu.apic_id == cpu_features.bsp_apic_id) bsp_found = true;
    }
    if (!cpu_features.apic || !bsp_found)
        return fail(Status::BspNotFound, "[CPU-TOPOLOGY] BSP ID NOT VALIDATED\r\n");
    if (!runtime_cpus.initialize(cpu_features.bsp_apic_id, &topology)) {
        return fail(Status::InvalidMadt, "[CPU-RUNTIME] TOPOLOGY REJECTED\r\n");
    }
    current_status = Status::Ready;
    log("[CPU-RUNTIME] REGISTERED CPUS="); decimal(runtime_cpus.count()); log("\r\n");
    log("[CPU-RUNTIME] EXCLUDED CPUS="); decimal(runtime_cpus.excluded_count()); log("\r\n");
    for (uint32_t i = 0; i < runtime_cpus.count(); ++i) {
        const auto* cpu = runtime_cpus.get(i);
        log("[CPU-RUNTIME] LOGICAL ID="); decimal(cpu->logical_id);
        log(" APIC ID="); decimal(cpu->apic_id);
        log(cpu->state == CpuRuntime::State::BootstrapOnline ? " BSP ONLINE\r\n" : " AP DISCOVERED\r\n");
    }
    log("[CPU-RUNTIME] BSP OWNERSHIP READY\r\n");
    log("[CPU-TOPOLOGY] DISCOVERED CPUS="); decimal(topology.cpu_count); log("\r\n");
    log("[CPU-TOPOLOGY] ENABLED CPUS="); decimal(topology.enabled_cpu_count); log("\r\n");
    log("[CPU-TOPOLOGY] LOCAL APIC="); hex(topology.local_apic_address); log("\r\n");
    log("[CPU-TOPOLOGY] IOAPIC COUNT="); decimal(topology.io_controller_count); log("\r\n");
    log("[CPU-TOPOLOGY] ISA OVERRIDE COUNT="); decimal(topology.override_count); log("\r\n");
    for (uint32_t i = 0; i < topology.io_controller_count; ++i) {
        const auto& io = topology.io_controllers[i];
        log("[CPU-TOPOLOGY] IOAPIC ID="); decimal(io.apic_id);
        log(" ADDRESS="); hex(io.address); log(" GSI BASE="); decimal(io.gsi_base); log("\r\n");
    }
    for (uint32_t i = 0; i < topology.override_count; ++i) {
        const auto& route = topology.overrides[i];
        log("[CPU-TOPOLOGY] ISA IRQ="); decimal(route.source_irq);
        log(" GSI="); decimal(route.gsi); log(" FLAGS="); hex(route.flags); log("\r\n");
    }
    log("[CPU-TOPOLOGY] BSP VALIDATED\r\n");
    log("[CPU-TOPOLOGY] RUNNING CPUS=1\r\n");
    log("[CPU-TOPOLOGY] PIC/PIT RETAINED\r\n");
    log("[CPU-TOPOLOGY] MADT READY\r\n");
    return true;
}

Status status() { return current_status; }
const CpuFeatures& features() { return cpu_features; }
const Boot::ACPI::InterruptTopology* interrupt_topology() { return current_status == Status::Ready ? &topology : nullptr; }
uint32_t discovered_cpu_count() { return current_status == Status::Ready ? topology.cpu_count : 0; }
uint32_t enabled_cpu_count() { return current_status == Status::Ready ? topology.enabled_cpu_count : 0; }
uint32_t running_cpu_count() {
    // The BSP is already executing before firmware discovery runs.
    return runtime_cpus.initialized() ? runtime_cpus.online_count() : 1;
}
const CpuRuntime::Table& runtime_table() { return runtime_cpus; }

#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
bool begin_ap_startup(uint32_t logical_id, uint32_t apic_id) {
    return current_status == Status::Ready && runtime_cpus.begin_startup(logical_id, apic_id);
}
bool confirm_ap_parked(uint32_t logical_id, uint32_t apic_id) {
    return runtime_cpus.confirm_parked(logical_id, apic_id);
}
bool mark_ap_startup_uncertain(uint32_t logical_id, uint32_t apic_id) {
    return runtime_cpus.mark_startup_uncertain(logical_id, apic_id);
}
void report_ap_startup_state() {
    log("[CPU-STARTUP] STARTED CPUS="); decimal(runtime_cpus.started_count()); log("\r\n");
    log("[CPU-STARTUP] PARKED APS="); decimal(runtime_cpus.parked_count()); log("\r\n");
    log("[CPU-STARTUP] UNCERTAIN APS="); decimal(runtime_cpus.startup_uncertain_count()); log("\r\n");
    log("[CPU-STARTUP] SCHEDULABLE CPUS="); decimal(runtime_cpus.online_count()); log("\r\n");
    for (uint32_t i = 1; i < runtime_cpus.count(); ++i) {
        const auto* cpu = runtime_cpus.get(i);
        log("[CPU-STARTUP] LOGICAL ID="); decimal(cpu->logical_id);
        log(" APIC ID="); decimal(cpu->apic_id);
        switch (cpu->state) {
            case CpuRuntime::State::Parked: log(" PARKED\r\n"); break;
            case CpuRuntime::State::StartupUncertain: log(" STARTUP UNCERTAIN\r\n"); break;
            case CpuRuntime::State::StartupPending: log(" STARTUP PENDING\r\n"); break;
            default: log(" DISCOVERED\r\n"); break;
        }
    }
}
#endif

}
