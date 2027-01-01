#include "rx_wake_policy.h"
#include "virtio_net.h"
#include "../drivers/virtio/virtio_net_protocol.h"
#include "../drivers/virtio/split_queue.h"
#include "../drivers/virtio/lifecycle_probe.h"
#include "../platform/clock.h"
#include "../platform/monotonic_deadline.h"
#include "../platform/pci.h"
#include "../port.h"
#if defined(__x86_64__)
#include "../platform/device_irq.h"
#include "../platform/msix_device.h"
#include "../platform/network_irq_mode.h"
#include "../platform/clock_source.h"
#include "../arch/x86/interrupt_state.h"
#include "../boot/boot_info.h"
#endif

namespace YuanxiangOS::Net::VirtioNet {
namespace {
namespace P = YuanxiangOS::Virtio::NetProtocol;
using Virtio::VirtioPCI;
using Virtio::VirtioPCITransport;
using Virtio::SplitQueue;
using Platform::PCI;
using Platform::PCIDevice;
using Platform::DmaBuffer;
using Platform::Clock;

VirtioPCITransport transport{};
PCIDevice device{};
SplitQueue rx_queue, tx_queue;
DmaBuffer rx_buffer, tx_buffer;
uint8_t mac[6]{};
bool active = false;
bool transport_enabled = false;
bool quarantined = false;
bool receiving = false;
bool failure_pending = false;
bool interrupt_mode = false;
#if defined(__x86_64__)
uint8_t interrupt_line = 0xff;
Platform::Msi::MsixDevice msix_device;
bool msix_mode = false;
// A failed interrupt teardown must survive subsequent stop attempts.
bool irq_teardown_unconfirmed = false;
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
bool withhold_irq_stop_confirmation = false;
#endif
Platform::DeviceIrqGuard msix_guard;
volatile bool rx_pending = false;
volatile bool irq_fault_pending = false;
volatile uint32_t rx_events = 0;
uint32_t consumed_events = 0;
uint32_t missed_notifications = 0;
uint32_t idle_scans_skipped = 0;
uint32_t hardware_rx_frames = 0;
uint64_t last_scan_ms = 0;
bool delivery_reported = false;
bool deferred_reported = false;
bool irq_diagnostics_reported = false;
bool sustained_delivery_reported = false;
#if defined(YUANXIANGOS_VIRTIO_NET_IRQ_LOSS_FIXTURE)
bool irq_loss_armed = false;
uint32_t recovered_rx_frames = 0;
#endif
#endif
void shutdown_internal(bool failed);

static_assert(Link::MaxFrameBytes == P::MaxFrameBytes, "Ethernet frame contract");

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

#if defined(__x86_64__)
bool arm_rx_notifications() {
#if defined(YUANXIANGOS_VIRTIO_NET_IRQ_LOSS_FIXTURE)
    // Suppress actual completion notifications while leaving RX DMA,
    // descriptors and the production watchdog mechanism operational.
    if (irq_loss_armed) return rx_queue.set_completion_interrupts(false);
#endif
    return rx_queue.set_completion_interrupts(true);
}

void log_irq_counter(const char* label, uint64_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char hex[19] = {'0', 'x'};
    for (unsigned i = 0; i < 16; ++i)
        hex[2 + i] = digits[(value >> (60u - 4u * i)) & 15u];
    hex[18] = 0;
    log(label);
    log(hex);
    log("\r\n");
}

bool handle_interrupt(void*) {
    if (!active || !interrupt_mode || !transport.isr) return false;
    const uint8_t cause = *transport.isr;
    if (!cause) return false;
    if (cause & ~3u) {
        rx_queue.set_completion_interrupts(false);
        irq_fault_pending = true;
        return false;
    }
    // ISR bit 0 is a shared queue completion indication, not an RX
    // identity. Only count it as RX when the RX used index has advanced.
    if ((cause & 1u) && rx_queue.completion_pending()) {
        rx_queue.set_completion_interrupts(false);
        rx_pending = true;
        ++rx_events;
    }
    // Configuration-change indications are acknowledged here. Link state
    // continues to be read using the generation-checked main-context API.
    return true;
}

bool handle_msix_interrupt(void*) {
    if (!active || !interrupt_mode || !msix_mode) return false;
    const bool completed = rx_queue.completion_pending();
    if (msix_guard.observe(completed) != Platform::DeviceIrqFault::None) {
        const bool masked = msix_device.mask_delivery();
        const bool suppressed = rx_queue.set_completion_interrupts(false);
        if (!masked || !suppressed) irq_teardown_unconfirmed = true;
        irq_fault_pending = true;
        return false;
    }
    // MSI-X identifies the RX queue directly. Never read the legacy ISR.
    if (!completed) return false;
    if (!rx_queue.set_completion_interrupts(false)) {
        if (!msix_device.mask_delivery()) irq_teardown_unconfirmed = true;
        irq_fault_pending = true;
        return false;
    }
    rx_pending = true;
    ++rx_events;
    return true;
}

bool set_queue_vector(uint16_t queue, uint16_t vector) {
    if (!transport.common || queue >= transport.common->num_queues) return false;
    transport.common->queue_select = queue;
    DmaBuffer::barrier();
    if (transport.common->queue_select != queue) return false;
    transport.common->queue_msix_vector = vector;
    DmaBuffer::barrier();
    return transport.common->queue_msix_vector == vector;
}

bool clear_msix_routing() {
    if (!transport.common) return false;
    constexpr uint16_t none = Platform::Msi::NoQueueVector;
    transport.common->msix_config = none;
    DmaBuffer::barrier();
    const bool config_ok = transport.common->msix_config == none;
    const bool rx_ok = set_queue_vector(P::ReceiveQueue, none);
    const bool tx_ok = set_queue_vector(P::TransmitQueue, none);
    return config_ok && rx_ok && tx_ok;
}

bool disable_interrupts() {
    if (!interrupt_mode) {
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
        // The pre-attachment fixture has no active IRQ subscription.
        // Simulate loss of teardown confirmation without generating interrupts.
        if (withhold_irq_stop_confirmation) {
            withhold_irq_stop_confirmation = false;
            irq_teardown_unconfirmed = true;
            log("[VIRTIO-LIFECYCLE-FAULT] NET IRQ STOP CONFIRMATION WITHHELD\r\n");
        }
#endif
        return !irq_teardown_unconfirmed && !msix_device.quarantined();
    }
    const auto flags = X86::save_and_disable_interrupts();
    const bool suppressed = rx_queue.set_completion_interrupts(false);
    if (msix_mode) {
        const bool masked = msix_device.mask_delivery();
        const bool cleared = masked && clear_msix_routing();
        const bool stopped = msix_device.stop();
        interrupt_mode = false;
        msix_mode = false;
        rx_pending = false;
        irq_fault_pending = false;
        const bool quiet = suppressed && masked && cleared && stopped;
        irq_teardown_unconfirmed = irq_teardown_unconfirmed || !quiet;
        X86::restore_interrupts(flags);
        return !irq_teardown_unconfirmed;
    }
    const uint16_t command = PCI::read16(device, 4);
    bool disabled = false;
    if (command != UINT16_MAX) {
        PCI::write16(device, 4, uint16_t(command | 0x400u));
        const uint16_t observed = PCI::read16(device, 4);
        disabled = observed != UINT16_MAX && (observed & 0x400u);
    }
    if (transport.isr) (void)*transport.isr;
    const bool detached = Platform::DeviceIrq::unsubscribe(transport.registry_id, interrupt_line);
    interrupt_mode = false;
    interrupt_line = 0xff;
    rx_pending = false;
    irq_fault_pending = false;
    const bool quiet = suppressed && disabled && detached;
    irq_teardown_unconfirmed = irq_teardown_unconfirmed || !quiet;
    X86::restore_interrupts(flags);
    return !irq_teardown_unconfirmed;
}

bool retain_polling() {
    if (!disable_interrupts()) {
        log("[VIRTIO-NET-IRQ] INTERRUPT DISABLE FAILED\r\n");
        shutdown_internal(true);
        return false;
    }
    log("[VIRTIO-NET-IRQ] POLLING FALLBACK\r\n");
    return true;
}
#endif

bool read_configuration(uint8_t (&address)[6], uint16_t& status) {
    if (!transport.common || !transport.device_config || transport.device_config_length < sizeof(P::Configuration)) return false;
    for (unsigned attempt = 0; attempt < 16; ++attempt) {
        const uint8_t generation = transport.common->config_generation;
        DmaBuffer::barrier();
        for (unsigned i = 0; i < 6; ++i) address[i] = transport.device_config[i];
        const uint8_t low = transport.device_config[6];
        const uint8_t high = transport.device_config[7];
        status = uint16_t(low) | (uint16_t(high) << 8);
        DmaBuffer::barrier();
        if (generation == transport.common->config_generation) return true;
    }
    return false;
}

bool valid_mac(const uint8_t (&address)[6]) {
    uint8_t nonzero = 0;
    for (uint8_t byte : address) nonzero |= byte;
    return nonzero && !(address[0] & 1u);
}

bool post_receive() {
    return rx_queue.descriptor(0, rx_buffer, 0, P::ReceiveBufferBytes, true, false) && rx_queue.submit(transport, 0);
}

bool fail(const char* message) {
    log(message);
    shutdown_internal(true);
    return false;
}

void shutdown_internal(bool failed) {
    active = false;
    failure_pending = failure_pending || failed;
    // RX callbacks may still hold a pointer into the DMA receive buffer.
    // Defer all reset and reclamation until the callback has returned.
    if (receiving || quarantined) return;
    failed = failure_pending;
    failure_pending = false;
    bool interrupts_quiet = true;
#if defined(__x86_64__)
    interrupts_quiet = disable_interrupts();
    if (!interrupts_quiet) failed = true;
#endif
    bool confirmed = interrupts_quiet;
    if (transport_enabled) {
        const bool reset_ok = VirtioPCI::reset(transport);
        PCI::write16(device, 4, uint16_t(transport.original_command & ~4u));
        const uint16_t command = PCI::read16(device, 4);
        confirmed = interrupts_quiet && reset_ok && command != UINT16_MAX && !(command & 4u);
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
        if (!failed && confirmed) {
            confirmed = false;
            log("[VIRTIO-LIFECYCLE-FAULT] NET RESET CONFIRMATION WITHHELD\r\n");
        }
#endif
        transport_enabled = false;
    }
    if (!confirmed) {
        rx_queue.release_after_reset(false);
        tx_queue.release_after_reset(false);
        rx_buffer.quarantine();
        tx_buffer.quarantine();
        quarantined = true;
        VirtioPCI::release_binding(transport, false, true);
        log("[VIRTIO-NET] DMA resources quarantined\r\n");
        return;
    }
    const bool rx_ok = rx_queue.release_after_reset(true);
    const bool tx_ok = tx_queue.release_after_reset(true);
    const bool rb_ok = rx_buffer.release_after_quiesce(true);
    const bool tb_ok = tx_buffer.release_after_quiesce(true);
    quarantined = !rx_ok || !tx_ok || !rb_ok || !tb_ok;
    if (quarantined) {
        VirtioPCI::release_binding(transport, false, true);
        log("[VIRTIO-NET] DMA release failed\r\n");
        return;
    }
    VirtioPCI::release_binding(transport, true, failed);
    transport = {};
    for (auto& byte : mac) byte = 0;
    log(failed ? "[VIRTIO-NET] FAILED AND DMA RELEASED\r\n" : "[VIRTIO-NET] STOPPED AND DMA RELEASED\r\n");
}
}

void shutdown() { shutdown_internal(false); }

bool initialize() {
    if (active) return true;
    if (quarantined || receiving || rx_queue.allocated() || tx_queue.allocated() || rx_buffer.ready() || tx_buffer.ready()) return false;
    if (!Memory::PhysicalMemory::ready() || !Clock::ready()) return false;
    PCIDevice devices[32]{};
    const uint32_t count = PCI::find_class_devices(0x02, devices, 32);
    bool discovered = false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& candidate = devices[i];
        if (candidate.vendor != P::Vendor || candidate.device != P::ModernDevice || candidate.subclass != 0) continue;
        if (!VirtioPCI::discover(candidate, transport, P::ModernDevice)) continue;
        device = candidate;
        discovered = true;
        break;
    }
    if (!discovered) return false;
    PCI::write16(device, 4, uint16_t((transport.original_command | 0x402u) & ~4u));
    transport_enabled = true;
    if ((PCI::read16(device, 4) & 0x406u) != 0x402u) return fail("[VIRTIO-NET] PCI command rejected\r\n");
    // Require MAC and link-status features; leave all offload features disabled.
    if (!VirtioPCI::negotiate(transport, 2, P::FeatureMac | P::FeatureStatus)) return fail("[VIRTIO-NET] Feature negotiation failed\r\n");
    uint16_t status = 0;
    if (!read_configuration(mac, status) || !valid_mac(mac)) return fail("[VIRTIO-NET] Invalid device configuration\r\n");
    if (!rx_queue.configure(transport, P::ReceiveQueue, 2) || !tx_queue.configure(transport, P::TransmitQueue, 2)) return fail("[VIRTIO-NET] Queue configuration failed\r\n");
    if (!rx_buffer.allocate(P::ReceiveBufferBytes) || !tx_buffer.allocate(P::TransmitBufferBytes)) return fail("[VIRTIO-NET] DMA allocation failed\r\n");
    if (!rx_buffer.publish() || !tx_buffer.publish()) return fail("[VIRTIO-NET] DMA publication failed\r\n");
    DmaBuffer::barrier();
    PCI::write16(device, 4, uint16_t(transport.original_command | 0x406u));
    if ((PCI::read16(device, 4) & 0x406u) != 0x406u) return fail("[VIRTIO-NET] Bus mastering rejected\r\n");
    transport.common->device_status = 15;
    if (transport.common->device_status != 15) return fail("[VIRTIO-NET] DRIVER_OK rejected\r\n");
    if (!post_receive()) return fail("[VIRTIO-NET] Initial RX publication failed\r\n");
    if (!VirtioPCI::activate_binding(transport)) return fail("[VIRTIO-NET] Device binding activation failed\r\n");
    active = true;
    log("[VIRTIO-NET] Platform DMA and SplitQueue ACTIVE\r\n");
    log("[VIRTIO-NET] MODERN PCI READY\r\n");
    return true;
}

bool ready() { return active; }

#if defined(__x86_64__)
void configure_interrupts_from_boot() {
    if (!active || interrupt_mode || !transport.isr) return;
    const auto* info = Boot::info();
    const char* command_line = info && (info->flags & (1u << 2)) && info->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline)) : nullptr;
    const auto mode = Platform::parse_network_irq_mode(command_line);
    if (mode == Platform::NetworkIrqMode::Poll) return;
    if (mode == Platform::NetworkIrqMode::Msix) {
        const auto flags = X86::save_and_disable_interrupts();
        if (!rx_queue.set_completion_interrupts(false) ||
            !tx_queue.set_completion_interrupts(false) ||
            !msix_device.prepare(transport.registry_id, 0, handle_msix_interrupt, nullptr)) {
            const bool unsafe = msix_device.quarantined();
            X86::restore_interrupts(flags);
            log("[VIRTIO-NET-IRQ] MSIX PREPARATION REJECTED\r\n");
            if (unsafe) shutdown_internal(true);
            else log("[VIRTIO-NET-IRQ] POLLING RETAINED\r\n");
            return;
        }
        msix_mode = true;
        interrupt_mode = true;
        rx_pending = true;
        irq_fault_pending = false;
        msix_guard = Platform::DeviceIrqGuard();
        rx_events = consumed_events = missed_notifications = 0;
        idle_scans_skipped = hardware_rx_frames = 0;
        delivery_reported = deferred_reported = irq_diagnostics_reported = false;
        sustained_delivery_reported = false;
        last_scan_ms = Platform::ClockSource::milliseconds();
        const bool routed = clear_msix_routing() &&
            set_queue_vector(P::ReceiveQueue, msix_device.index());
        if (!routed) {
            X86::restore_interrupts(flags);
            log("[VIRTIO-NET-IRQ] MSIX QUEUE ROUTING REJECTED\r\n");
            retain_polling();
            return;
        }
        if (!msix_device.enable()) {
            interrupt_mode = msix_mode = false;
            X86::restore_interrupts(flags);
            log("[VIRTIO-NET-IRQ] MSIX ENABLE FAILED\r\n");
            shutdown_internal(true);
            return;
        }
        if (!arm_rx_notifications()) {
            X86::restore_interrupts(flags);
            retain_polling();
            return;
        }
        X86::restore_interrupts(flags);
        log("[VIRTIO-NET-IRQ] MSIX RX ACTIVE\r\n");
        log_irq_counter("[VIRTIO-NET-IRQ] msix_vector=", msix_device.vector());
        return;
    }
    if (mode != Platform::NetworkIrqMode::Intx) {
        log("[VIRTIO-NET-IRQ] INVALID MODE; POLLING RETAINED\r\n");
        return;
    }
    const auto flags = X86::save_and_disable_interrupts();
    const uint16_t command = PCI::read16(device, 4);
    if (command == UINT16_MAX || !(command & 0x400u)) {
        X86::restore_interrupts(flags);
        log("[VIRTIO-NET-IRQ] UNSAFE PCI COMMAND; POLLING RETAINED\r\n");
        return;
    }
    (void)*transport.isr;
    const uint8_t line = PCI::read8(device, 0x3c);
    if (!Platform::DeviceIrq::subscribe(transport.registry_id, line, handle_interrupt, nullptr)) {
        X86::restore_interrupts(flags);
        log("[VIRTIO-NET-IRQ] ROUTE REJECTED; POLLING RETAINED\r\n");
        return;
    }
    interrupt_line = line;
    interrupt_mode = true;
    rx_pending = true;
    irq_fault_pending = false;
    rx_events = consumed_events = missed_notifications = 0;
    idle_scans_skipped = hardware_rx_frames = 0;
    delivery_reported = deferred_reported = irq_diagnostics_reported = false;
    sustained_delivery_reported = false;
    last_scan_ms = Platform::ClockSource::milliseconds();
    PCI::write16(device, 4, uint16_t(command & ~0x400u));
    const uint16_t observed = PCI::read16(device, 4);
    if (observed == UINT16_MAX || (observed & 0x400u) ||
        !rx_queue.set_completion_interrupts(true)) {
        X86::restore_interrupts(flags);
        retain_polling();
        return;
    }
    // Main context performs the initial drain and rearm. TX completion
    // notifications remain suppressed throughout interrupt mode.
    X86::restore_interrupts(flags);
    log("[VIRTIO-NET-IRQ] INTX RX ACTIVE\r\n");
}
#endif

#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FIXTURE)
bool lifecycle_test() {
    namespace Probe = YuanxiangOS::Virtio::LifecycleProbe;
#if defined(YUANXIANGOS_VIRTIO_LIFECYCLE_FAULT_FIXTURE)
    const auto rx_address = rx_buffer.cpu_address();
    const auto tx_address = tx_buffer.cpu_address();
    // Select IRQ teardown confirmation loss independently of reset failure.
    const auto* info = Boot::info();
    const char* cursor = info && (info->flags & (1u << 2)) && info->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline)) : nullptr;
    constexpr char option[] = "yuanxiangos.netstopfault=irq";
    struct Space { static bool test(char c) { return c == 32 || c == 9 || c == 13 || c == 10; } };
    while (cursor && *cursor) {
        while (Space::test(*cursor)) ++cursor;
        if (!*cursor) break;
        const char* token = cursor;
        while (*cursor && !Space::test(*cursor)) ++cursor;
        unsigned i = 0;
        while (i < sizeof(option) - 1 && token + i < cursor && token[i] == option[i]) ++i;
        if (i == sizeof(option) - 1 && token + i == cursor) withhold_irq_stop_confirmation = true;
    }
    const bool irq_fault = withhold_irq_stop_confirmation;
    const bool isolated = Probe::quarantine(Platform::DriverKind::VirtioNet,
        [] { shutdown(); }, [] { return initialize(); }, [] { return ready(); },
        [&] {
            uint8_t observed[6]{};
            return quarantined && !link_up() && !mac_address(observed) &&
                   rx_queue.allocated() && tx_queue.allocated() &&
                   !rx_queue.ready() && !tx_queue.ready() &&
                   rx_buffer.quarantined() && tx_buffer.quarantined() &&
                   rx_buffer.cpu_address() == rx_address && tx_buffer.cpu_address() == tx_address;
        });
    if (irq_fault) {
        const bool retained = isolated && irq_teardown_unconfirmed && !withhold_irq_stop_confirmation;
        Probe::log(retained ? "[VIRTIO-LIFECYCLE-FAULT] NET IRQ STOP DMA RETAINED PASS\r\n" : "[VIRTIO-LIFECYCLE-FAULT] NET IRQ STOP FAIL\r\n");
    }
    Probe::log(isolated ? "[VIRTIO-LIFECYCLE-FAULT] NET QUARANTINE PASS\r\n" : "[VIRTIO-LIFECYCLE-FAULT] NET FAIL\r\n");
    // Never attach a quarantined NIC to Link or lwIP.
    return false;
#else
    uint8_t original_mac[6]{};
    if (!mac_address(original_mac)) return false;
    const bool passed = Probe::cycles(Platform::DriverKind::VirtioNet,
        [] { shutdown(); }, [] { return initialize(); }, [] { return ready(); },
        [&] {
            uint8_t observed[6]{};
            if (!mac_address(observed) || !rx_queue.pending() || tx_queue.pending() ||
                !rx_buffer.published() || !tx_buffer.published()) return false;
            for (unsigned i = 0; i < 6; ++i) if (observed[i] != original_mac[i]) return false;
            return true;
        });
    Probe::log(passed ? "[VIRTIO-LIFECYCLE] NET THREE CYCLES PASS\r\n" : "[VIRTIO-LIFECYCLE] NET FAIL\r\n");
    return passed;
#endif
}
#endif

uint64_t wake_delay_ns(uint64_t now_ns) {
    RxWakeState state{};
#if defined(__x86_64__)
    const auto flags=X86::save_and_disable_interrupts();
    state.active=active;
    state.interrupt_mode=interrupt_mode;
    state.pending=rx_pending || rx_events!=consumed_events;
    state.fault=failure_pending || irq_fault_pending ||
        (interrupt_mode && !msix_mode &&
         Platform::DeviceIrq::fault(interrupt_line)!=Platform::DeviceIrqFault::None);
    state.last_scan_ms=last_scan_ms;
    X86::restore_interrupts(flags);
#else
    state.active=active;
    state.fault=failure_pending;
#endif
    return rx_wake_delay(state,now_ns);
}

bool link_up() {
    if (!active || !transport.common || !(transport.common->device_status & 4u) ||
        (transport.common->device_status & 0xc0u)) return false;
    uint8_t address[6]{};
    uint16_t status = 0;
    return read_configuration(address, status) && (status & P::StatusLinkUp);
}

bool mac_address(uint8_t (&out)[6]) {
    if (!active) return false;
    for (unsigned i = 0; i < 6; ++i) out[i] = mac[i];
    return true;
}

bool transmit(const uint8_t* frame, uint16_t length) {
    if (!frame || length < P::EthernetHeaderBytes || length > Link::MaxFrameBytes || !link_up()) return false;
    if (tx_queue.pending()) return false;
    auto* buffer = reinterpret_cast<volatile uint8_t*>(tx_buffer.cpu_address());
    for (unsigned i = 0; i < sizeof(P::Header); ++i) buffer[i] = 0;
    for (uint16_t i = 0; i < length; ++i) buffer[sizeof(P::Header) + i] = frame[i];
    if (!tx_queue.descriptor(0, tx_buffer, 0, sizeof(P::Header) + length, false, false) || !tx_queue.submit(transport, 0)) {
        // RX callbacks may transmit synchronously. Defer reset until the
        // callback returns, so its receive buffer cannot be reclaimed early.
        shutdown_internal(true);
        return false;
    }
    const Platform::MonotonicDeadline deadline(500);
    for (uint32_t spin = 0; spin < 20000000u; ++spin) {
        uint32_t used = 0;
        const auto result = tx_queue.poll(transport, used, !interrupt_mode);
        if (result == SplitQueue::Completion::Complete && used == 0) return true;
        if (result == SplitQueue::Completion::Invalid || result == SplitQueue::Completion::Complete) break;
        if (deadline.expired()) break;
        asm volatile("pause" ::: "memory");
    }
    log("[VIRTIO-NET] TX completion failed\r\n");
    shutdown_internal(true);
    return false;
}

void poll(Link::Receive receive, uint32_t budget) {
    if (!active || !receive || !budget || receiving) return;
    if (!transport.common || !(transport.common->device_status & 4u) ||
        (transport.common->device_status & 0xc0u)) { shutdown_internal(true); return; }
#if defined(__x86_64__)
    bool hardware_notified = false;
#if defined(YUANXIANGOS_VIRTIO_NET_IRQ_LOSS_FIXTURE)
    if (interrupt_mode && !irq_loss_armed && delivery_reported && deferred_reported &&
        Platform::ClockSource::milliseconds() >= 3000u) {
        const auto flags = X86::save_and_disable_interrupts();
        if (!rx_pending && !rx_queue.completion_pending()) {
            irq_loss_armed = rx_queue.set_completion_interrupts(false);
            if (irq_loss_armed)
                log("[VIRTIO-NET-IRQ-FAULT] RX NOTIFICATION SUPPRESSED\r\n");
        }
        X86::restore_interrupts(flags);
    }
#endif
    if (interrupt_mode && !irq_diagnostics_reported &&
        Platform::ClockSource::milliseconds() >= 5000u) {
        irq_diagnostics_reported = true;
        const auto flags = X86::save_and_disable_interrupts();
        Platform::DeviceIrqStats stats{};
        if (msix_mode) {
            Platform::Msi::VectorRecord record{};
            if (Platform::MsiIrq::inspect(msix_device.vector(), record)) stats = record.stats;
        } else {
            stats = Platform::DeviceIrq::stats(interrupt_line);
        }
        const uint32_t events = rx_events;
        const uint32_t frames = hardware_rx_frames;
        const uint32_t misses = missed_notifications;
        const bool completed = rx_queue.completion_pending();
        X86::restore_interrupts(flags);
        log_irq_counter("[VIRTIO-NET-IRQ] dispatched=", stats.dispatched);
        log_irq_counter("[VIRTIO-NET-IRQ] handled=", stats.handled);
        log_irq_counter("[VIRTIO-NET-IRQ] unclaimed=", stats.unclaimed);
        log_irq_counter("[VIRTIO-NET-IRQ] rx_events=", events);
        log_irq_counter("[VIRTIO-NET-IRQ] hardware_rx_frames=", frames);
        log_irq_counter("[VIRTIO-NET-IRQ] watchdog_misses=", misses);
        log_irq_counter("[VIRTIO-NET-IRQ] completion_pending=", completed ? 1u : 0u);
        log_irq_counter("[VIRTIO-NET-IRQ] idle_scans_skipped=", idle_scans_skipped);
    }
    if (interrupt_mode) {
        const auto fault = msix_mode ? Platform::DeviceIrqFault::None : Platform::DeviceIrq::fault(interrupt_line);
        if (fault != Platform::DeviceIrqFault::None || irq_fault_pending) {
            if (fault != Platform::DeviceIrqFault::None)
                log("[VIRTIO-NET-IRQ] SHARED ROUTE QUARANTINED\r\n");
            if (!retain_polling()) return;
        }
    }
    if (interrupt_mode) {
        const auto flags = X86::save_and_disable_interrupts();
        if (msix_mode) msix_guard.service_checkpoint();
        const uint64_t now = Platform::ClockSource::milliseconds();
        const uint32_t events = rx_events;
        hardware_notified = events != consumed_events;
        const bool pending = rx_pending;
        if (!pending && !hardware_notified && now - last_scan_ms < 20u) {
            ++idle_scans_skipped;
            const bool report_deferred = !deferred_reported && hardware_rx_frames != 0;
            if (report_deferred) deferred_reported = true;
            X86::restore_interrupts(flags);
            if (report_deferred)
                log("[VIRTIO-NET-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS\r\n");
            return;
        }
        const bool completed = rx_queue.completion_pending();
        // An empty watchdog scan must not create a receive notification
        // suppression window. Leave the posted RX request armed.
        if (!completed) {
            rx_pending = false;
            consumed_events = events;
            last_scan_ms = now;
            const bool armed = arm_rx_notifications();
            if (armed && rx_queue.completion_pending()) rx_pending = true;
            X86::restore_interrupts(flags);
            if (!armed) retain_polling();
            return;
        }
        // Suppress notifications before consuming and recycling RX storage.
        const bool suppressed = rx_queue.set_completion_interrupts(false);
        rx_pending = false;
        consumed_events = events;
        last_scan_ms = now;
        if (hardware_notified) missed_notifications = 0;
        else if (!pending && completed) {
            ++missed_notifications;
#if defined(YUANXIANGOS_VIRTIO_NET_IRQ_LOSS_FIXTURE)
            if (irq_loss_armed)
                log("[VIRTIO-NET-IRQ-FAULT] REAL RX WATCHDOG MISS\r\n");
#endif
        }
        X86::restore_interrupts(flags);
        if (!suppressed || missed_notifications >= 3u) {
            if (missed_notifications >= 3u)
                log("[VIRTIO-NET-IRQ] RX WATCHDOG MISS LIMIT REACHED\r\n");
            if (!retain_polling()) return;
        }
    }
#endif
    for (uint32_t i = 0; i < budget && active; ++i) {
        uint32_t length = 0;
        const auto result = rx_queue.poll(transport, length, !interrupt_mode);
        if (result == SplitQueue::Completion::Waiting) break;
        if (result == SplitQueue::Completion::Invalid) { shutdown_internal(true); return; }
        const auto* buffer = reinterpret_cast<const uint8_t*>(rx_buffer.cpu_address());
        if (length >= sizeof(P::Header) + P::EthernetHeaderBytes && length <= sizeof(P::Header) + Link::MaxFrameBytes) {
            const auto* header = reinterpret_cast<const P::Header*>(buffer);
            // No checksum or segmentation offloads were negotiated.
            if (header->flags == 0 && header->gso_type == 0) {
                receiving = true;
                receive(buffer + sizeof(P::Header), static_cast<uint16_t>(length - sizeof(P::Header)));
                receiving = false;
#if defined(__x86_64__)
                if (hardware_notified) {
                    ++hardware_rx_frames;
                    hardware_notified = false;
                }
#if defined(YUANXIANGOS_VIRTIO_NET_IRQ_LOSS_FIXTURE)
                if (irq_loss_armed && !interrupt_mode && ++recovered_rx_frames == 4u)
                    log("[VIRTIO-NET-IRQ-FAULT] POST FALLBACK RX PASS\r\n");
#endif
#endif
            }
        }
        if (!active) { shutdown_internal(failure_pending); return; }
#if defined(__x86_64__)
        if (interrupt_mode) {
            // Only one RX chain can be outstanding. Arm notifications
            // before publishing its replacement, not after kicking it.
            // A device may complete the new buffer synchronously during
            // the queue notification MMIO write.
            const auto flags = X86::save_and_disable_interrupts();
            const bool posted = arm_rx_notifications() && post_receive();
            X86::restore_interrupts(flags);
            if (!posted) { shutdown_internal(true); return; }
            // Yield after one IRQ-mode buffer. Do not consume the next
            // completion before its interrupt callback can record it.
            break;
        }
#endif
        if (!post_receive()) { shutdown_internal(true); return; }
    }
#if defined(__x86_64__)
    if (active && interrupt_mode) {
        const auto flags = X86::save_and_disable_interrupts();
        // The replacement RX chain was armed before publication.
        // Do not suppress its notifications again here. An actual ISR
        // owns suppression after observing the completed used index.
        // If delivery is genuinely absent, the 20ms watchdog will
        // observe the completion and apply the existing miss limit.
        X86::restore_interrupts(flags);
        // Prove repeated hardware-assisted RX rather than relying on
        // the single DHCP notification observed during initial startup.
        if (!sustained_delivery_reported && hardware_rx_frames >= 32u) {
            sustained_delivery_reported = true;
            log_irq_counter("[VIRTIO-NET-IRQ] sustained_hardware_rx_frames=", hardware_rx_frames);
            log("[VIRTIO-NET-IRQ] SUSTAINED HARDWARE RX DELIVERY PASS\r\n");
        }
        if (!delivery_reported && hardware_rx_frames) {
            delivery_reported = true;
            log("[VIRTIO-NET-IRQ] HARDWARE RX DELIVERY PASS\r\n");
        }
        if (!deferred_reported && hardware_rx_frames && idle_scans_skipped) {
            deferred_reported = true;
            log("[VIRTIO-NET-IRQ] DEFERRED RX AND IDLE SCAN SUPPRESSION PASS\r\n");
        }
    }
#endif
}

}
