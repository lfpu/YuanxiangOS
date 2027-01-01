#include "msi_probe.h"

#if defined(YUANXIANGOS_MSI_PROBE_FIXTURE)
#include "msi_device.h"
#include "device_binding.h"
#include "apic_irq.h"
#include "monotonic_deadline.h"
#include "../memory/device_mmio.h"
#include "../arch/x86/interrupt_state.h"
#include "../port.h"

namespace YuanxiangOS::Platform::MsiProbe {
namespace {
constexpr uint16_t Vendor = 0x1234;
constexpr uint16_t Device = 0x11e8;
constexpr uint32_t Identification = 0x00;
constexpr uint32_t InterruptStatus = 0x24;
constexpr uint32_t InterruptRaise = 0x60;
constexpr uint32_t InterruptAck = 0x64;
constexpr uint32_t ProbeCause = 1u;
DeviceBinding binding;
Msi::MsiDevice message;
volatile uint32_t* registers = nullptr;
volatile uint32_t delivered = 0;
volatile bool unexpected = false;

void log(const char* text) {
    while (*text) {
        for (unsigned attempt = 0; attempt < 10000u; ++attempt) {
            if (inb(0x3fd) & 0x20u) { outb(0x3f8, uint8_t(*text)); break; }
        }
        ++text;
    }
}
void log_value(const char* label, uint64_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char hex[19] = {'0', 'x'};
    for (unsigned i = 0; i < 16; ++i)
        hex[2 + i] = digits[(value >> (60u - i * 4u)) & 15u];
    hex[18] = 0;
    log(label);
    log(hex);
    log("\r\n");
}

uint32_t read(uint32_t offset) { return registers[offset / 4u]; }
void write(uint32_t offset, uint32_t value) { registers[offset / 4u] = value; }

bool handle(void*) {
    const uint32_t cause = read(InterruptStatus);
    if (cause != ProbeCause) {
        unexpected = true;
        if (cause && cause != UINT32_MAX) write(InterruptAck, cause);
        message.mask_delivery();
        return false;
    }
    write(InterruptAck, cause);
    if (read(InterruptStatus) != 0) {
        unexpected = true;
        message.mask_delivery();
        return false;
    }
    ++delivered;
    return true;
}

bool wait_delivery(uint32_t expected) {
    const MonotonicDeadline deadline(200);
    for (uint32_t spin = 0; spin < 10000000u; ++spin) {
        if (unexpected || delivered > expected) return false;
        if (delivered == expected) return true;
        if (deadline.expired()) break;
        asm volatile("pause" ::: "memory");
    }
    return false;
}
}

bool run() {
    log("[MSI-PROBE] START\r\n");
    if (!ApicIrq::active()) return false;
    DeviceRecord target{};
    unsigned found = 0;
    for (uint32_t i = 0; i < devices().count(); ++i) {
        DeviceRecord record{};
        if (!devices().enumerate(i, record)) return false;
        if (record.pci.vendor == Vendor && record.pci.device == Device) {
            target = record;
            ++found;
        }
    }
    if (found != 1 || target.presence != DevicePresence::Present ||
        target.state != DeviceState::Discovered) return false;
    const auto& pci = target.pci;
    if (!binding.begin(pci, DriverKind::Other)) return false;
    PCIMemoryResource resource{};
    if (!PCI::memory_resource(pci, 0, resource)) {
        binding.fail(DeviceError::ResourceInvalid, false);
        return false;
    }
    if (resource.length != 0x100000u || !binding.add_resource(0, resource)) {
        binding.fail(DeviceError::ResourceInvalid, true);
        return false;
    }
    const uint16_t original = PCI::read16(pci, 4);
    if (original == UINT16_MAX) { binding.fail(DeviceError::ResourceInvalid, false); return false; }
    uintptr_t address = 0;
    if (resource.base < 0x100000000ULL) {
        if (Memory::validate_device_mmio(resource.base, resource.length)) address = uintptr_t(resource.base);
    } else {
        address = Memory::VirtualMemory::map_device_mmio(resource.base, resource.length);
    }
    if (!address) { binding.fail(DeviceError::ResourceInvalid, true); return false; }
    const auto root = Memory::VirtualMemory::kernel_directory();
    for (uint64_t offset = 0; offset < resource.length; offset += Memory::PageSize) {
        const auto page = address + uintptr_t(offset);
        const auto mapped = Memory::VirtualMemory::translate(root, page);
        if (!mapped.present || mapped.user || !mapped.writable || mapped.physical != resource.base + offset ||
            !Memory::VirtualMemory::mmio_mapping(page)) {
            binding.fail(DeviceError::ResourceInvalid, true);
            return false;
        }
    }
    // Establish MMIO access while keeping bus mastering and INTx disabled.
    // Do not authorize device-originated transactions before identifying EDU.
    PCI::write16(pci, 4, uint16_t((original | 0x402u) & ~4u));
    const uint16_t initial_command = PCI::read16(pci, 4);
    if (initial_command == UINT16_MAX || (initial_command & 0x406u) != 0x402u) {
        binding.fail(DeviceError::InitializationFailed, false);
        return false;
    }
    registers = reinterpret_cast<volatile uint32_t*>(address);
    if ((read(Identification) & 0xffffu) != 0xedu) {
        binding.fail(DeviceError::Unsupported, false);
        return false;
    }
    write(InterruptAck, UINT32_MAX);
    if (read(InterruptStatus) || !binding.activate()) {
        binding.fail(DeviceError::InitializationFailed, false);
        return false;
    }
    const DeviceId owner = binding.id();
    // A disabled bus master must reject MSI preparation without consuming
    // a vector or leaving a callback registered.
    if (message.prepare(owner, handle, nullptr) || message.vector() ||
        message.prepared() || message.enabled() || message.quarantined()) {
        message.stop();
        binding.stop(false);
        log("[MSI-PROBE] FAIL\r\n");
        return false;
    }
    log("[MSI-PROBE] DISABLED BUS MASTER REJECTED PASS\r\n");
    // The isolated EDU endpoint is now identified, registered and quiet.
    // MSI requires device-originated memory writes; no DMA engine is armed.
    PCI::write16(pci, 4, uint16_t(initial_command | 4u));
    const uint16_t enabled_command = PCI::read16(pci, 4);
    bool ok = enabled_command != UINT16_MAX &&
              (enabled_command & 0x406u) == 0x406u &&
              message.prepare(owner, handle, nullptr) && message.enable();
    const uint8_t vector = message.vector();
    if (ok) {
        log("[MSI-PROBE] PCI MSI ENABLED\r\n");
        log_value("[MSI-PROBE] VECTOR=", vector);
        log_value("[MSI-PROBE] PCI COMMAND=", PCI::read16(pci, 4));
        Msi::Capabilities caps{};
        const auto read8 = [&](unsigned offset) { return PCI::read8(pci, uint8_t(offset)); };
        const auto read16 = [&](unsigned offset) { return PCI::read16(pci, uint8_t(offset)); };
        const auto read32 = [&](unsigned offset) { return PCI::read32(pci, uint8_t(offset)); };
        if (Msi::discover(read8, read16, read32, caps) && caps.msi.offset) {
            log_value("[MSI-PROBE] CONTROL=", caps.msi.control);
            log_value("[MSI-PROBE] ADDRESS LOW=", read32(caps.msi.offset + 4u));
            if (caps.msi.address64) log_value("[MSI-PROBE] ADDRESS HIGH=", read32(caps.msi.offset + 8u));
            log_value("[MSI-PROBE] DATA=", read16(caps.msi.message_data_offset));
        }
    }
    for (uint32_t i = 1; ok && i <= 32u; ++i) {
        write(InterruptRaise, ProbeCause);
        const bool received = wait_delivery(i);
        const uint32_t status = read(InterruptStatus);
        ok = received && status == 0;
        if (!ok) {
            log_value("[MSI-PROBE] FAILED MESSAGE INDEX=", i);
            log_value("[MSI-PROBE] DELIVERED=", delivered);
            log_value("[MSI-PROBE] DEVICE STATUS=", status);
            log_value("[MSI-PROBE] UNEXPECTED CAUSE=", unexpected ? 1u : 0u);
            log_value("[MSI-PROBE] APIC VECTOR IDLE=", ApicIrq::message_vector_idle(vector) ? 1u : 0u);
        }
    }
    Msi::VectorRecord statistics{};
    const bool inspected = MsiIrq::inspect(vector, statistics);
    if (inspected) {
        log_value("[MSI-PROBE] DISPATCHED=", statistics.stats.dispatched);
        log_value("[MSI-PROBE] HANDLED=", statistics.stats.handled);
        log_value("[MSI-PROBE] UNCLAIMED=", statistics.stats.unclaimed);
    }
    ok = ok && inspected && statistics.owner == owner &&
         statistics.stats.dispatched == 32u && statistics.stats.handled == 32u &&
         statistics.stats.unclaimed == 0u && ApicIrq::message_vector_idle(vector);
    if (ok) log("[MSI-PROBE] 32 HARDWARE MESSAGES AND EOI PASS\r\n");
    write(InterruptAck, UINT32_MAX);
    const bool stopped = message.stop();
    ok = ok && stopped && MsiIrq::inspect(vector, statistics) &&
         statistics.state == Msi::VectorState::Retired && !statistics.handler;
    if (ok) {
        // Generate another actual device cause after retirement. With MSI
        // disabled and PCI INTx masked, no old callback may execute.
        write(InterruptRaise, ProbeCause);
        const MonotonicDeadline deadline(50);
        uint32_t spin = 0;
        for (; spin < 10000000u && !deadline.expired(); ++spin) asm volatile("pause" ::: "memory");
        ok = deadline.expired() && delivered == 32u && read(InterruptStatus) == ProbeCause;
        write(InterruptAck, ProbeCause);
        ok = ok && read(InterruptStatus) == 0 && ApicIrq::message_vector_idle(vector);
    }
    const uint16_t before_stop = PCI::read16(pci, 4);
    if (before_stop != UINT16_MAX)
        PCI::write16(pci, 4, uint16_t((before_stop | 0x400u) & ~4u));
    const uint16_t command = PCI::read16(pci, 4);
    const bool safe = stopped && !message.quarantined() && command != UINT16_MAX &&
                      (command & 0x404u) == 0x400u && read(InterruptStatus) == 0;
    const bool released = binding.stop(safe);
    registers = nullptr;
    ok = ok && safe && released && !unexpected;
    log(ok ? "[MSI-PROBE] RETIRED VECTOR NO CALLBACK PASS\r\n" : "[MSI-PROBE] FAIL\r\n");
    return ok;
}
}
#endif
