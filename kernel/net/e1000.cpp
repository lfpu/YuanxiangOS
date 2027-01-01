#include "rx_wake_policy.h"
#include "../memory/device_mmio.h"
#include "e1000.h"
#include "link.h"
#include "../drivers/virtio/lifecycle_probe.h"
#include "../platform/pci.h"
#include "../platform/device_binding.h"
#include "../memory/physical_memory.h"
#include "../platform/dma.h"
#include "../port.h"
#if defined(__x86_64__)
#include "../platform/device_irq.h"
#include "../platform/network_irq_mode.h"
#include "../platform/clock_source.h"
#include "../arch/x86/interrupt_state.h"
#include "../boot/boot_info.h"
#endif

namespace YuanxiangOS::Net::E1000 {
namespace {
using Platform::PCI;
using Platform::PCIDevice;
using Memory::PhysicalMemory;
using Memory::VirtualMemory;
constexpr unsigned RingSize = 16;
constexpr unsigned BufferBytes = 2048;
constexpr unsigned DataPages = (2 * RingSize * BufferBytes) / Memory::PageSize;
constexpr uint32_t Ctrl = 0x0000, Status = 0x0008, Eerd = 0x0014;
constexpr uint32_t Icr = 0x00c0, Imc = 0x00d8;
constexpr uint32_t Ims = 0x00d0;
#if defined(__x86_64__)
constexpr uint32_t RxInterrupts = (1u << 7) | (1u << 6) | (1u << 4);
#endif
constexpr uint32_t Rctl = 0x0100, Tctl = 0x0400, Tipg = 0x0410;
constexpr uint32_t Rdbal = 0x2800, Rdbah = 0x2804, Rdlen = 0x2808;
constexpr uint32_t Rdh = 0x2810, Rdt = 0x2818;
constexpr uint32_t Tdbal = 0x3800, Tdbah = 0x3804, Tdlen = 0x3808;
constexpr uint32_t Tdh = 0x3810, Tdt = 0x3818;
constexpr uint32_t Mta = 0x5200, Ral = 0x5400, Rah = 0x5404;
constexpr uint32_t Reset = 1u << 26;
constexpr uint32_t RegisterBytes = 0x20000;

struct RxDesc {
    uint64_t address;
    uint16_t length, checksum;
    uint8_t status, errors;
    uint16_t special;
};
struct TxDesc {
    uint64_t address;
    uint16_t length;
    uint8_t cso, command, status, css;
    uint16_t special;
};
static_assert(sizeof(RxDesc) == 16 && sizeof(TxDesc) == 16);
static_assert(RingSize * sizeof(RxDesc) * 2 <= Memory::PageSize);
static_assert((DataPages * Memory::PageSize) == 2 * RingSize * BufferBytes);

uintptr_t registers = 0, buffers = 0;
Platform::DmaBuffer ring_storage, data_storage;
bool dma_quarantined = false;
Platform::DeviceBinding binding;
volatile RxDesc* rx = nullptr;
volatile TxDesc* tx = nullptr;
unsigned next_rx = 0, next_tx = 0;
bool active = false, dropping = false;
bool polling = false;
struct PollScope {
    PollScope() { polling = true; }
    ~PollScope() { polling = false; }
};
PCIDevice lifecycle_device{};
bool lifecycle_device_valid = false;
#if defined(__x86_64__)
PCIDevice interrupt_device{};
bool interrupt_mode = false;
uint8_t interrupt_line = 0xff;
volatile bool rx_pending = false;
volatile uint32_t rx_interrupt_events = 0;
uint32_t consumed_interrupt_events = 0;
volatile bool irq_fault_pending = false;
uint64_t last_rx_scan_ms = 0;
uint32_t idle_scans_skipped = 0;
uint32_t interrupt_scans = 0;
uint32_t watchdog_scans = 0;
uint32_t watchdog_missed_events = 0;
#if defined(YUANXIANGOS_NETIRQ_LOSS_FIXTURE) || defined(YUANXIANGOS_NETIRQ_UNCLAIMED_FIXTURE) || defined(YUANXIANGOS_NETIRQ_CLAIMED_FIXTURE)
bool irq_fixture_armed = false;
uint32_t fixture_recovered_frames = 0;
#endif
#endif
uint8_t mac[6] = {};

uint32_t read(uint32_t offset) {
    return *reinterpret_cast<volatile uint32_t*>(registers + offset);
}
void write(uint32_t offset, uint32_t value) {
    *reinterpret_cast<volatile uint32_t*>(registers + offset) = value;
}
void barrier() { Platform::DmaBuffer::barrier(); }

bool bar_address(const PCIDevice& dev, uintptr_t& address) {
    const uint32_t raw = PCI::read32(dev, 0x10);
    const uint32_t type = (raw >> 1) & 3u;
    if (!raw || raw == UINT32_MAX || (raw & 1u) || (type != 0 && type != 2)) return false;
    if (type == 2 && PCI::read32(dev, 0x14) != 0) return false;
    const uint64_t base = raw & 0xfffffff0u;
    if (base & (RegisterBytes - 1)) return false;
    // UEFI may assign PCI MMIO below 3 GiB. Validate the actual resource
    // against physical page ownership and supervisor-only uncached mappings
    // instead of imposing the historical graphics aperture boundary.
    if (!Memory::validate_device_mmio(base, RegisterBytes)) return false;
    const auto root = VirtualMemory::kernel_directory();
    if (!root) return false;
    for (uint64_t addr = base; addr < base + RegisterBytes; addr += Memory::PageSize) {
        const auto map = VirtualMemory::translate(root, static_cast<uintptr_t>(addr));
        if (!map.present || map.user || !map.writable || map.physical != addr) return false;
    }
    address = static_cast<uintptr_t>(base);
    return true;
}

void serial_char(char ch) {
    for (unsigned i = 0; i < 10000; ++i) {
        if (inb(0x3fd) & 0x20u) { outb(0x3f8, static_cast<uint8_t>(ch)); return; }
    }
}
void serial_text(const char* text) {
    while (*text) serial_char(*text++);
}
void report_ready() {
    constexpr char digits[] = "0123456789abcdef";
    serial_text("[E1000] 82540EM READY mac=");
    for (unsigned i = 0; i < 6; ++i) {
        if (i) serial_char(':');
        serial_char(digits[mac[i] >> 4]);
        serial_char(digits[mac[i] & 15]);
    }
    serial_text(link_up() ? " link=up\r\n" : " link=down\r\n");
}

bool valid_mac() {
    uint8_t present = 0;
    for (uint8_t b : mac) present |= b;
    return present && !(mac[0] & 1u);
}
bool load_mac() {
    const uint32_t low = read(Ral), high = read(Rah);
    for (unsigned i = 0; i < 4; ++i) mac[i] = static_cast<uint8_t>(low >> (8 * i));
    mac[4] = static_cast<uint8_t>(high);
    mac[5] = static_cast<uint8_t>(high >> 8);
    if (valid_mac()) return true;
    for (unsigned word = 0; word < 3; ++word) {
        write(Eerd, 1u | (word << 8));
        uint32_t value = 0;
        for (unsigned tries = 0; tries < 10000; ++tries) {
            value = read(Eerd);
            if (value & 0x10u) break;
            asm volatile("pause");
        }
        if (value == UINT32_MAX || !(value & 0x10u)) return false;
        mac[word * 2] = static_cast<uint8_t>(value >> 16);
        mac[word * 2 + 1] = static_cast<uint8_t>(value >> 24);
    }
    return valid_mac();
}
}

namespace {
void report_bar(const PCIDevice& dev) {
    constexpr char digits[] = "0123456789abcdef";
    const auto field = [&](const char* name, uint32_t value) {
        serial_text(name);
        serial_text("0x");
        for (int shift = 28; shift >= 0; shift -= 4)
            serial_char(digits[(value >> shift) & 15u]);
    };
    serial_text("[E1000] PCI resource");
    const uint32_t bar = PCI::read32(dev, 0x10);
    field(" BAR0=", bar);
    field(" BAR1=", PCI::read32(dev, 0x14));
    field(" command=", PCI::read16(dev, 4));
    const uintptr_t base = bar & 0xfffffff0u;
    field(" supervisor_mmio=", YuanxiangOS::Memory::VirtualMemory::mmio_mapping(base) ? 1u : 0u);
    serial_text("\r\n");
}
}

bool initialize() {
    if (active) return true;
    if (dma_quarantined || binding.held() || ring_storage.ready() || data_storage.ready()) return false;
    if (!PhysicalMemory::ready()) return false;
    PCIDevice devices[16];
    const unsigned count = PCI::find_class_devices(0x02, devices, 16);
    const PCIDevice* device = nullptr;
    for (unsigned i = 0; i < count; ++i) {
        const auto& candidate = devices[i];
        if (lifecycle_device_valid &&
            (candidate.bus != lifecycle_device.bus ||
             candidate.slot != lifecycle_device.slot ||
             candidate.function != lifecycle_device.function ||
             candidate.vendor != lifecycle_device.vendor ||
             candidate.device != lifecycle_device.device)) continue;
        if (PCI::read16(candidate, 0) != candidate.vendor ||
            PCI::read16(candidate, 2) != candidate.device) continue;
        if (candidate.subclass == 0 && candidate.vendor == 0x8086 &&
            candidate.device == 0x100e) {
            if (!binding.begin(candidate, Platform::DriverKind::E1000)) continue;
            report_bar(candidate);
            Platform::PCIMemoryResource resource{};
            if (!PCI::memory_resource(candidate, 0, resource)) {
                // BAR sizing failure may leave the hardware state uncertain.
                binding.fail(Platform::DeviceError::ResourceInvalid, false);
                serial_text("[E1000] BAR discovery failed; device quarantined\r\n");
                continue;
            }
            if (!binding.add_resource(0, resource)) {
                binding.fail(Platform::DeviceError::ResourceConflict, true);
                serial_text("[E1000] BAR claim rejected\r\n");
                continue;
            }
            if (resource.length < RegisterBytes || !bar_address(candidate, registers) || uint64_t(registers) != resource.base) {
                binding.fail(Platform::DeviceError::ResourceInvalid, true);
                registers = 0;
                serial_text("[E1000] MMIO resource rejected\r\n");
                continue;
            }
            device = &candidate;
            break;
        }
    }
    if (!device) return false;
    const uint16_t command = PCI::read16(*device, 4);
    // Enable MMIO, keep bus mastering disabled until the rings are complete.
    PCI::write16(*device, 4, static_cast<uint16_t>((command | 2u) & ~4u));
    auto fail = [&]() {
        bool confirmed = true;
        // Confirm reset even when initialization failed before DMA publication.
        // The registry must not permit rebinding a controller in an unknown state.
        if (registers && (PCI::read16(*device, 4) & 2u)) {
            write(Imc, UINT32_MAX);
            write(Rctl, 0);
            write(Tctl, 0);
            const uint32_t ctrl = read(Ctrl);
            confirmed = ctrl != UINT32_MAX;
            if (confirmed) {
                write(Ctrl, ctrl | Reset);
                unsigned spin = 0;
                for (; spin < 100000u && (read(Ctrl) & Reset); ++spin) asm volatile("pause" ::: "memory");
                confirmed = spin < 100000u && read(Ctrl) != UINT32_MAX;
            }
        }
        PCI::write16(*device, 4, static_cast<uint16_t>(command & ~4u));
        confirmed = confirmed && !(PCI::read16(*device, 4) & 4u);
        if (confirmed) {
            const bool rings_ok = ring_storage.release_after_quiesce(true);
            const bool data_ok = data_storage.release_after_quiesce(true);
            dma_quarantined = !rings_ok || !data_ok;
        } else {
            ring_storage.quarantine();
            data_storage.quarantine();
            dma_quarantined = true;
        }
        binding.fail(Platform::DeviceError::InitializationFailed, confirmed && !dma_quarantined);
        if (dma_quarantined) serial_text("[E1000] DMA resources quarantined\r\n");
        active = false;
        registers = buffers = 0;
        rx = nullptr;
        tx = nullptr;
        next_rx = next_tx = 0;
        dropping = false;
        return false;
    };
    if ((PCI::read16(*device, 4) & 6u) != 2u) return fail();
    write(Imc, UINT32_MAX);
    const uint32_t control = read(Ctrl);
    if (control == UINT32_MAX) return fail();
    write(Ctrl, control | Reset);
    unsigned tries = 0;
    for (; tries < 100000 && (read(Ctrl) & Reset); ++tries) asm volatile("pause");
    if (tries == 100000) return fail();
    write(Imc, UINT32_MAX);
    (void)read(Icr);
    write(Rctl, 0);
    write(Tctl, 0);
    if (!load_mac()) return fail();

    if (!ring_storage.allocate(Memory::PageSize)) return fail();
    if (!data_storage.allocate(DataPages * Memory::PageSize)) return fail();
    const uintptr_t rings = ring_storage.cpu_address();
    buffers = data_storage.cpu_address();
    rx = reinterpret_cast<volatile RxDesc*>(rings);
    const uintptr_t tx_base = rings + RingSize * sizeof(RxDesc);
    tx = reinterpret_cast<volatile TxDesc*>(tx_base);
    for (unsigned i = 0; i < RingSize; ++i) {
        rx[i].address = data_storage.device_address() + i * BufferBytes;
        rx[i].length = rx[i].checksum = rx[i].special = 0;
        rx[i].status = rx[i].errors = 0;
        tx[i].address = data_storage.device_address() + (RingSize + i) * BufferBytes;
        tx[i].length = tx[i].special = 0;
        tx[i].cso = tx[i].command = tx[i].css = 0;
        tx[i].status = 1;
    }
    for (unsigned i = 0; i < 128; ++i) write(Mta + 4 * i, 0);
    write(Ral, uint32_t(mac[0]) | (uint32_t(mac[1]) << 8) | (uint32_t(mac[2]) << 16) | (uint32_t(mac[3]) << 24));
    write(Rah, (1u << 31) | uint32_t(mac[4]) | (uint32_t(mac[5]) << 8));
    if (!ring_storage.publish() || !data_storage.publish()) return fail();
    const uint64_t rx_dma = ring_storage.device_address();
    const uint64_t tx_dma = rx_dma + RingSize * sizeof(RxDesc);
    write(Rdbal, static_cast<uint32_t>(rx_dma)); write(Rdbah, static_cast<uint32_t>(rx_dma >> 32));
    write(Rdlen, RingSize * sizeof(RxDesc)); write(Rdh, 0); write(Rdt, RingSize - 1);
    write(Tdbal, static_cast<uint32_t>(tx_dma)); write(Tdbah, static_cast<uint32_t>(tx_dma >> 32));
    write(Tdlen, RingSize * sizeof(TxDesc)); write(Tdh, 0); write(Tdt, 0);
    write(Tipg, 10u | (8u << 10) | (6u << 20));
    write(Ctrl, read(Ctrl) | (1u << 6)); // Set Link Up.
    barrier();
    PCI::write16(*device, 4, static_cast<uint16_t>(command | 6u));
    if ((PCI::read16(*device, 4) & 6u) != 6u) return fail();
    write(Tctl, (1u << 1) | (1u << 3) | (15u << 4) | (64u << 12));
    write(Rctl, (1u << 1) | (1u << 15) | (1u << 26)); // EN, BAM, SECRC; 2048-byte buffers.
    (void)read(Status);
    if (!binding.activate()) return fail();
    lifecycle_device = *device;
    lifecycle_device_valid = true;
#if defined(__x86_64__)
    interrupt_device = *device;
#endif
    active = true;
    serial_text("[DEVICE] ACTIVE E1000\r\n");
    serial_text("[E1000] Platform DMA buffers ACTIVE\r\n");
    report_ready();
    return true;
}

#if defined(__x86_64__)
namespace {

bool handle_rx_interrupt(void*) {
    if (!active || !interrupt_mode || !registers) return false;
#if defined(YUANXIANGOS_NETIRQ_UNCLAIMED_FIXTURE)
    // Deliberately retain the asserted hardware source. The production
    // shared IRQ guard must bound repeated unclaimed PIC delivery.
    if (irq_fixture_armed) return false;
#elif defined(YUANXIANGOS_NETIRQ_CLAIMED_FIXTURE)
    // Claim without acknowledging the source to exercise the independent
    // dispatch budget, not the consecutive-unclaimed threshold.
    if (irq_fixture_armed) return true;
#endif
    const uint32_t cause = read(Icr);
    if (cause == UINT32_MAX) {
        write(Imc, UINT32_MAX);
        irq_fault_pending = true;
        return false;
    }
    if (!(cause & RxInterrupts)) return false;
    // Mask this device, not the shared controller line. The main context
    // drains descriptors with a bounded budget before rearming the device.
    write(Imc, UINT32_MAX);
    (void)read(Status);
    rx_pending = true;
    ++rx_interrupt_events;
    return true;
}

void retain_polling() {
    const auto flags = X86::save_and_disable_interrupts();
    if (interrupt_mode) {
        write(Imc, UINT32_MAX);
        (void)read(Icr);
        const uint16_t command = PCI::read16(interrupt_device, 4);
        if (command != UINT16_MAX)
            PCI::write16(interrupt_device, 4, uint16_t(command | 0x400u));
        (void)read(Status);
        const bool detached = Platform::DeviceIrq::unsubscribe(binding.id(), interrupt_line);
#if defined(YUANXIANGOS_NETIRQ_UNCLAIMED_FIXTURE) || defined(YUANXIANGOS_NETIRQ_CLAIMED_FIXTURE)
        if (irq_fixture_armed) {
            const auto stats = Platform::DeviceIrq::stats(interrupt_line);
            const auto reason = Platform::DeviceIrq::fault(interrupt_line);
#if defined(YUANXIANGOS_NETIRQ_UNCLAIMED_FIXTURE)
            const bool expected = reason == Platform::DeviceIrqFault::UnclaimedStorm &&
                stats.unclaimed >= Platform::DeviceIrqUnclaimedLimit;
#else
            const bool expected = reason == Platform::DeviceIrqFault::DispatchBudgetExceeded &&
                stats.handled >= Platform::DeviceIrqBurstLimit;
#endif
            const bool isolated = detached && expected &&
                Platform::DeviceIrq::subscribers(interrupt_line) == 0 &&
                (read(Ims) & RxInterrupts) == 0 &&
                (PCI::read16(interrupt_device, 4) & 0x400u) != 0;
            serial_text(isolated ? "[NETIRQ-FAULT] STORM ISOLATION PASS\r\n" :
                                   "[NETIRQ-FAULT] STORM ISOLATION FAIL\r\n");
        }
#else
        (void)detached;
#endif
    }
    interrupt_mode = false;
    rx_pending = false;
    irq_fault_pending = false;
    interrupt_line = 0xff;
    X86::restore_interrupts(flags);
    serial_text("[E1000-IRQ] POLLING FALLBACK\r\n");
}

void report_irq_progress() {
    static bool delivery_reported = false;
    static bool deferred_reported = false;
    if (!delivery_reported && interrupt_scans) {
        delivery_reported = true;
        serial_text("[E1000-IRQ] HARDWARE RX DELIVERY PASS\r\n");
    }
    if (!deferred_reported && interrupt_scans && idle_scans_skipped) {
        deferred_reported = true;
        serial_text("[E1000-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS\r\n");
    }
}
}

void configure_interrupts_from_boot() {
    if (!active || interrupt_mode) return;
    const auto* info = Boot::info();
    const char* command_line = info && (info->flags & (1u << 2)) && info->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline)) : nullptr;
    const auto mode = Platform::parse_network_irq_mode(command_line);
    if (mode == Platform::NetworkIrqMode::Poll) return;
    if (mode != Platform::NetworkIrqMode::Intx) {
        serial_text("[E1000-IRQ] INVALID MODE; POLLING RETAINED\r\n");
        return;
    }
    const auto flags = X86::save_and_disable_interrupts();
    write(Imc, UINT32_MAX);
    (void)read(Icr);
    const uint8_t line = PCI::read8(interrupt_device, 0x3c);
    if (!Platform::DeviceIrq::subscribe(binding.id(), line, handle_rx_interrupt, nullptr)) {
        X86::restore_interrupts(flags);
        serial_text("[E1000-IRQ] ROUTE REJECTED; POLLING RETAINED\r\n");
        return;
    }
    interrupt_line = line;
    interrupt_mode = true;
    rx_pending = true; // Drain descriptors produced before IRQ activation.
    last_rx_scan_ms = Platform::ClockSource::milliseconds();
    const uint16_t command = PCI::read16(interrupt_device, 4);
    if (command == UINT16_MAX) {
        retain_polling();
        X86::restore_interrupts(flags);
        return;
    }
    PCI::write16(interrupt_device, 4, uint16_t(command & ~0x400u));
    if (PCI::read16(interrupt_device, 4) & 0x400u) {
        retain_polling();
        X86::restore_interrupts(flags);
        return;
    }
    write(Ims, RxInterrupts);
    (void)read(Status);
    X86::restore_interrupts(flags);
    serial_text("[E1000-IRQ] INTX RX ACTIVE\r\n");
}
#endif

// Controlled lifecycle operation: only before upper-layer Link attachment.
// Active network stacks must not call this until an explicit detach protocol exists.
bool stop_before_attach() {
    if (YuanxiangOS::Net::Link::ready() || polling) return false;
    if (!active) return !dma_quarantined && !binding.held();
    if (!lifecycle_device_valid || !binding.held()) return false;
#if defined(__x86_64__)
    // Interrupt delivery is configured only after Link attachment.
    // Refuse this operation if an IRQ subscription already exists.
    if (interrupt_mode || interrupt_line != 0xff) return false;
#endif
    active = false;
    bool confirmed = false;
    const uint16_t initial_command = PCI::read16(lifecycle_device, 4);
    if (initial_command != UINT16_MAX && (initial_command & 2u)) {
        PCI::write16(lifecycle_device, 4, uint16_t(initial_command | 0x400u));
        write(Imc, UINT32_MAX);
        (void)read(Icr);
        write(Rctl, 0);
        write(Tctl, 0);
        (void)read(Status);
        const uint32_t control = read(Ctrl);
        if (control != UINT32_MAX) {
            write(Ctrl, control | Reset);
            for (unsigned attempt = 0; attempt < 100000; ++attempt) {
                const uint32_t value = read(Ctrl);
                if (value == UINT32_MAX) break;
                if (!(value & Reset)) {
                    confirmed = true;
                    break;
                }
                asm volatile("pause");
            }
        }
        write(Imc, UINT32_MAX);
        (void)read(Icr);
        const uint32_t mask = read(Ims);
        confirmed = confirmed && mask == 0;
    }
    const uint16_t command = PCI::read16(lifecycle_device, 4);
    if (command != UINT16_MAX)
        PCI::write16(lifecycle_device, 4, uint16_t((command | 0x400u) & ~4u));
    const uint16_t final_command = PCI::read16(lifecycle_device, 4);
    confirmed = confirmed && final_command != UINT16_MAX &&
                (final_command & 0x404u) == 0x400u;
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
    if (confirmed) {
        serial_text("[E1000-LIFECYCLE-FAULT] RESET CONFIRMATION WITHHELD\r\n");
        confirmed = false;
    }
#endif
    if (!confirmed) {
        ring_storage.quarantine();
        data_storage.quarantine();
        dma_quarantined = true;
        binding.stop(false);
        serial_text("[E1000] DMA resources quarantined\r\n");
        return false;
    }
    const bool rings_ok = ring_storage.release_after_quiesce(true);
    const bool data_ok = data_storage.release_after_quiesce(true);
    dma_quarantined = !rings_ok || !data_ok;
    const bool stopped = binding.stop(!dma_quarantined);
    if (dma_quarantined || !stopped) {
        dma_quarantined = true;
        serial_text("[E1000] DMA release or binding transition failed\r\n");
        return false;
    }
    rx = nullptr;
    tx = nullptr;
    registers = buffers = 0;
    next_rx = next_tx = 0;
    dropping = false;
    serial_text("[E1000] STOPPED AND DMA RELEASED\r\n");
    return true;
}

#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
bool lifecycle_test() {
    namespace Probe = YuanxiangOS::Virtio::LifecycleProbe;
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
    const auto ring_address = ring_storage.cpu_address();
    const auto data_address = data_storage.cpu_address();
    const bool ok = Probe::quarantine(Platform::DriverKind::E1000,
        [] { stop_before_attach(); }, [] { return initialize(); },
        [] { return active; }, [&] {
            return dma_quarantined && !binding.held() &&
                   ring_storage.cpu_address() == ring_address &&
                   data_storage.cpu_address() == data_address;
        });
    serial_text(ok ? "[E1000-LIFECYCLE-FAULT] QUARANTINE PASS\r\n" :
                     "[E1000-LIFECYCLE-FAULT] FAIL\r\n");
    // An isolated controller must never be published to Link.
    return false;
#else
    uint8_t original_mac[6]{};
    if (!mac_address(original_mac)) return false;
    const auto baseline = PhysicalMemory::stats();
    bool stop_verified = true;
    const bool ok = Probe::cycles(Platform::DriverKind::E1000,
        [&] {
            const bool stopped = stop_before_attach();
            const auto released = PhysicalMemory::stats();
            stop_verified = stop_verified && stopped && !binding.held() &&
                !ring_storage.ready() && !data_storage.ready() &&
                !rx && !tx && !buffers && !registers &&
                !next_rx && !next_tx &&
                released.allocated_pages + DataPages + 1 == baseline.allocated_pages &&
                released.free_pages == baseline.free_pages + DataPages + 1 &&
                stop_before_attach();
        }, [] { return initialize(); }, [] { return active; }, [&] {
            uint8_t current_mac[6]{};
            if (!stop_verified || !binding.held() || !mac_address(current_mac) ||
                !ring_storage.ready() || !data_storage.ready() ||
                !rx || !tx || next_rx || next_tx) return false;
            for (unsigned i = 0; i < 6; ++i)
                if (current_mac[i] != original_mac[i]) return false;
            return true;
        });
    serial_text(ok ? "[E1000-LIFECYCLE] THREE CYCLES PASS\r\n" :
                     "[E1000-LIFECYCLE] FAIL\r\n");
    if (!ok) stop_before_attach();
    return ok;
#endif
}
#endif

uint64_t wake_delay_ns(uint64_t now_ns) {
    RxWakeState state{};
#if defined(__x86_64__)
    const auto flags=X86::save_and_disable_interrupts();
    state.active=active;
    state.interrupt_mode=interrupt_mode;
    state.pending=rx_pending || rx_interrupt_events!=consumed_interrupt_events;
    state.fault=irq_fault_pending || (interrupt_mode &&
        Platform::DeviceIrq::fault(interrupt_line)!=Platform::DeviceIrqFault::None);
    state.last_scan_ms=last_rx_scan_ms;
    X86::restore_interrupts(flags);
#else
    state.active=active;
#endif
    return rx_wake_delay(state,now_ns);
}

bool link_up() { return active && (read(Status) & 2u); }
bool mac_address(uint8_t (&out)[6]) {
    if (!active) return false;
    for (unsigned i = 0; i < 6; ++i) out[i] = mac[i];
    return true;
}

bool transmit(const uint8_t* frame, uint16_t length) {
    if (!link_up() || !frame || length < 14 || length > MaxFrameBytes) return false;
    auto& d = tx[next_tx];
    const unsigned tail = (next_tx + 1) % RingSize;
    if (tail == read(Tdh) || !(d.status & 1u)) return false;
    auto* buffer = reinterpret_cast<uint8_t*>(buffers + (RingSize + next_tx) * BufferBytes);
    for (unsigned i = 0; i < length; ++i) buffer[i] = frame[i];
    d.length = length;
    d.command = 0x0b; // EOP | IFCS | RS.
    d.status = 0;
    barrier();
    next_tx = tail;
    write(Tdt, next_tx);
    return true;
}

void poll(Receive receive, uint32_t budget) {
    if (!active || polling || !receive || !budget) return;
    const PollScope scope;
#if defined(__x86_64__)
    if (interrupt_mode) {
        const auto fault = Platform::DeviceIrq::fault(interrupt_line);
        if (fault != Platform::DeviceIrqFault::None) {
            serial_text(fault == Platform::DeviceIrqFault::UnclaimedStorm
                ? "[E1000-IRQ] UNCLAIMED STORM QUARANTINED\r\n"
                : "[E1000-IRQ] DISPATCH BUDGET QUARANTINED\r\n");
            retain_polling();
        } else if (irq_fault_pending) retain_polling();
    }
    bool from_interrupt = false;
    if (interrupt_mode) {
        const auto flags = X86::save_and_disable_interrupts();
        const uint64_t now = Platform::ClockSource::milliseconds();
        from_interrupt = rx_pending;
        const uint32_t event_snapshot = rx_interrupt_events;
        const bool notified_by_hardware = event_snapshot != consumed_interrupt_events;
        const bool watchdog = now - last_rx_scan_ms >= 20u;
        if (!from_interrupt && !watchdog) {
            ++idle_scans_skipped;
            X86::restore_interrupts(flags);
            return;
        }
        rx_pending = false;
        consumed_interrupt_events = event_snapshot;
        last_rx_scan_ms = now;
        // Sample descriptor readiness before masking the device. Frames
        // arriving during the intentional masked drain are not lost IRQs.
        const bool ready_before_mask = (rx[next_rx].status & 1u) != 0;
        write(Imc, UINT32_MAX);
        (void)read(Status);
        const uint32_t cause = read(Icr);
        if (cause == UINT32_MAX) irq_fault_pending = true;
        if (notified_by_hardware) {
            watchdog_missed_events = 0;
            if (ready_before_mask) ++interrupt_scans;
        } else if (!from_interrupt) ++watchdog_scans;
        const bool missed = !from_interrupt && !notified_by_hardware && ready_before_mask;
        if (missed) {
            ++watchdog_missed_events;
#if defined(YUANXIANGOS_NETIRQ_LOSS_FIXTURE)
            if (irq_fixture_armed)
                serial_text("[NETIRQ-FAULT] REAL RX WATCHDOG MISS\r\n");
#endif
        }
        const bool fallback = irq_fault_pending || watchdog_missed_events >= 3u;
        X86::restore_interrupts(flags);
        if (fallback) {
            if (watchdog_missed_events >= 3u)
                serial_text("[E1000-IRQ] RX WATCHDOG MISS LIMIT REACHED\r\n");
            retain_polling();
        }
    }
#endif
    for (uint32_t consumed = 0; consumed < budget; ++consumed) {
        auto& d = rx[next_rx];
        const uint8_t status = d.status;
        if (!(status & 1u)) break;
        barrier();
        const bool eop = (status & 2u) != 0;
        const uint16_t length = d.length;
        if (!dropping && eop && !d.errors && length >= 14 && length <= MaxFrameBytes) {
            const auto* frame = reinterpret_cast<const uint8_t*>(buffers + next_rx * BufferBytes);
            receive(frame, length);
#if defined(__x86_64__) && (defined(YUANXIANGOS_NETIRQ_LOSS_FIXTURE) || defined(YUANXIANGOS_NETIRQ_UNCLAIMED_FIXTURE) || defined(YUANXIANGOS_NETIRQ_CLAIMED_FIXTURE))
            if (irq_fixture_armed && !interrupt_mode && ++fixture_recovered_frames == 4u)
                serial_text("[NETIRQ-FAULT] POST FALLBACK RX PASS\r\n");
#endif
        }
        dropping = !eop;
        d.status = 0;
        barrier();
        write(Rdt, next_rx);
        next_rx = (next_rx + 1) % RingSize;
    }
#if defined(__x86_64__)
    if (interrupt_mode) {
        const auto flags = X86::save_and_disable_interrupts();
        // Close the drain/rearm race without clearing newly pending work.
        const uint32_t cause = read(Icr);
        const bool pending = (rx[next_rx].status & 1u) || rx_pending || (cause & RxInterrupts);
        if (cause == UINT32_MAX) irq_fault_pending = true;
        else if (pending) rx_pending = true;
        else {
#if defined(YUANXIANGOS_NETIRQ_LOSS_FIXTURE)
            if (!irq_fixture_armed)
#endif
                write(Ims, RxInterrupts);
            (void)read(Status);
        }
        X86::restore_interrupts(flags);
        report_irq_progress();
#if defined(YUANXIANGOS_NETIRQ_LOSS_FIXTURE) || defined(YUANXIANGOS_NETIRQ_UNCLAIMED_FIXTURE) || defined(YUANXIANGOS_NETIRQ_CLAIMED_FIXTURE)
        // Arm only after normal hardware delivery and an empty drain.
        // Do not alter descriptor contents, guard counters or watchdog counters.
        if (!irq_fixture_armed && interrupt_scans && idle_scans_skipped &&
            Platform::ClockSource::milliseconds() >= 3000u) {
            const auto fixture_flags = X86::save_and_disable_interrupts();
            if (!rx_pending && !(rx[next_rx].status & 1u) &&
                (read(Ims) & RxInterrupts) == RxInterrupts) {
                irq_fixture_armed = true;
#if defined(YUANXIANGOS_NETIRQ_LOSS_FIXTURE)
                write(Imc, UINT32_MAX);
                (void)read(Status);
                serial_text("[NETIRQ-FAULT] RX NOTIFICATION MASKED\r\n");
#else
                serial_text("[NETIRQ-FAULT] LEVEL SOURCE ASSERTED\r\n");
                // E1000 Interrupt Cause Set: assert an actual PCI INTx
                // source, rather than invoking the software dispatcher.
                write(0x00c8, 1u << 7);
                (void)read(Status);
#endif
            }
            X86::restore_interrupts(fixture_flags);
        }
#endif
    }
#endif
}

}
