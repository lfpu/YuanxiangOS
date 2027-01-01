#include "virtio_blk.h"
#if defined(__x86_64__)
#include "completion_irq_policy.h"
#include "../arch/x86/interrupt_state.h"
#endif
#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
#include "../platform/msix_device.h"
#include "../boot/boot_info.h"
#endif
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#include "block_write_policy.h"
#include "../boot/boot_info.h"
#endif
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#include "update_fixture_device.h"
#if defined(YUANXIANGOS_UPDATE_EXECUTION_FIXTURE)
#include "../services/update_execution_boot_policy.h"
#endif
#include "../boot/boot_info.h"
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
#error Update storage and legacy block-write fixtures are mutually exclusive
#endif
#endif
#include "../drivers/virtio/virtio_blk_protocol.h"
#include "../drivers/virtio/split_queue.h"
#include "../platform/clock.h"
#include "../platform/monotonic_deadline.h"
#include "../platform/pci.h"
#include "../port.h"

namespace YuanxiangOS::Storage::VirtioBlk {
namespace {
namespace P = YuanxiangOS::Virtio::BlockProtocol;
using Virtio::VirtioPCI;
using Virtio::VirtioPCITransport;
using Virtio::SplitQueue;
using Platform::PCI;
using Platform::PCIDevice;
using Platform::DmaBuffer;
using Platform::Clock;

VirtioPCITransport transport{};
PCIDevice device{};
SplitQueue queue;
DmaBuffer request_buffer;
DeviceId registered_id = InvalidDevice;
uint64_t capacity = 0;
uint32_t features = 0;
bool active = false;
bool transport_enabled = false;
bool quarantined = false;
bool media_read_only = false;
#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
Platform::Msi::MsixDevice completion_msix;
Platform::DeviceIrqGuard completion_guard;
CompletionIrq::Hint completion_hint;
bool completion_irq_requested = false;
bool completion_irq_active = false;
bool completion_irq_fault = false;
bool completion_irq_teardown_unconfirmed = false;
uint32_t completion_irq_events = 0;
uint32_t completion_irq_verified = 0;
uint32_t completion_poll_verified = 0;
uint32_t completion_last_scan = 0;
bool completion_irq_reported = false;
bool completion_irq_suppress_next = false;
#endif
#if defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
// One-shot diagnostic injection, armed only by the trusted block probe.
bool withhold_async_completion = false;
bool withhold_async_reset_confirmation = false;
#endif
bool busy = false;
bool identity_bound = false;
PCIDevice bound_device{};
#if defined(YUANXIANGOS_PCI_CHANGE_FIXTURE) && defined(__x86_64__)
bool withhold_next_stop_confirmation = false;
#endif

bool backend_ready(void*);
Result backend_read(void*, uint64_t, uint32_t, void*);
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
bool write_authorized = false;
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
namespace UpdatePolicy = Services::Update::StorageBootPolicy;
namespace UpdateLayout = Services::Update::FixtureLayout;
UpdateFixtureDevice::Authority update_authority;
UpdatePolicy::Mode update_mode = UpdatePolicy::Mode::Off;
#endif
Result backend_write(void*, uint64_t, uint32_t, const void*);
Result backend_flush(void*);
const Operations backend_operations{backend_ready, backend_read, backend_write, backend_flush};
#else
const Operations backend_operations{backend_ready, backend_read, nullptr, nullptr};
#endif

bool same_device(const PCIDevice& a, const PCIDevice& b) {
    return a.bus == b.bus && a.slot == b.slot && a.function == b.function &&
           a.vendor == b.vendor && a.device == b.device &&
           a.class_code == b.class_code && a.subclass == b.subclass;
}

static_assert(Storage::SectorBytes == P::SectorBytes, "Block sector contract");
static_assert(MaxTransferSectors * Storage::SectorBytes <= P::DataCapacity, "Transfer buffer capacity");

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

void log_hex(uint64_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char text[19] = {'0','x'};
    for (unsigned i = 0; i < 16; ++i) text[i + 2] = digits[(value >> (60u - i * 4u)) & 15u];
    log(text);
}

bool read_geometry(uint64_t& sectors, uint32_t& block_size) {
    if (!transport.common || !transport.device_config || transport.device_config_length < 8) return false;
    if ((features & P::FeatureBlockSize) && transport.device_config_length < 24) return false;
    for (unsigned attempt = 0; attempt < 16; ++attempt) {
        const uint8_t generation = transport.common->config_generation;
        DmaBuffer::barrier();
        uint64_t current_capacity = 0;
        for (unsigned i = 0; i < 8; ++i) current_capacity |= uint64_t(transport.device_config[i]) << (i * 8u);
        uint32_t current_block_size = P::SectorBytes;
        if (features & P::FeatureBlockSize) {
            current_block_size = 0;
            for (unsigned i = 0; i < 4; ++i) current_block_size |= uint32_t(transport.device_config[20 + i]) << (i * 8u);
        }
        DmaBuffer::barrier();
        if (generation == transport.common->config_generation) {
            sectors = current_capacity;
            block_size = current_block_size;
            return true;
        }
    }
    return false;
}

// Check PCI identity without accessing the device's MMIO registers.
// A missing or replaced controller cannot provide trustworthy reset evidence.
bool identity_present() {
#if defined(__x86_64__)
    Platform::DeviceRecord record{};
    if (!transport.registry_id || !Platform::devices().inspect(transport.registry_id, record) ||
        record.presence != Platform::DevicePresence::Present) return false;
#endif
    const uint32_t id = PCI::read32(device, 0);
    if (!uint16_t(id) || uint16_t(id) == 0xffffu) {
#if defined(__x86_64__)
        Platform::devices().observe_presence(transport.registry_id, nullptr);
#endif
        return false;
    }
    const uint32_t type = PCI::read32(device, 8);
    const PCIDevice observed{device.bus, device.slot, device.function,
        uint16_t(id), uint16_t(id >> 16), uint8_t(type >> 24), uint8_t(type >> 16)};
#if defined(__x86_64__)
    Platform::devices().observe_presence(transport.registry_id, &observed);
#endif
    return same_device(device, observed);
}

#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
// Dedicated BSP MSI-X callback. Never consume descriptors or publish task
// completion here. The main context independently validates all DMA results.
bool handle_completion_irq(void*) {
    if (!completion_irq_active) return false;
    const bool claimed = completion_hint.active() && completion_hint.notify();
    if (claimed) ++completion_irq_events;
    if (completion_guard.observe(claimed) != Platform::DeviceIrqFault::None) {
        completion_irq_fault = true;
        completion_hint.quarantine();
        if (!completion_msix.mask_delivery()) completion_irq_teardown_unconfirmed = true;
    }
    return claimed;
}

bool set_completion_route(uint16_t vector) {
    if (!transport.common || !identity_present()) return false;
    auto* c = transport.common;
    if (P::RequestQueue >= c->num_queues) return false;
    c->msix_config = Platform::Msi::NoQueueVector;
    c->queue_select = P::RequestQueue;
    DmaBuffer::barrier();
    if (c->queue_select != P::RequestQueue || c->msix_config != Platform::Msi::NoQueueVector) return false;
    c->queue_msix_vector = vector;
    DmaBuffer::barrier();
    return c->queue_msix_vector == vector;
}

bool stop_completion_irq(bool present) {
    const auto flags = X86::save_and_disable_interrupts();
    bool quiet = !completion_irq_teardown_unconfirmed && !completion_msix.quarantined();
    completion_irq_active = false;
    if (completion_msix.prepared() || completion_msix.enabled()) {
        if (!present) {
            // Software-only retirement: do not touch the vanished device.
            Platform::MsiIrq::retire(completion_msix.vector(), transport.registry_id, false);
            quiet = false;
        } else {
            const bool suppressed = queue.set_completion_interrupts(false);
            const bool masked = completion_msix.mask_delivery();
            const bool cleared = masked && set_completion_route(Platform::Msi::NoQueueVector);
            const bool stopped = completion_msix.stop();
            quiet = quiet && suppressed && masked && cleared && stopped;
        }
    }
    completion_irq_teardown_unconfirmed = !quiet;
    if (quiet) completion_hint = CompletionIrq::Hint{};
    else completion_hint.quarantine();
    X86::restore_interrupts(flags);
    return quiet;
}

bool start_completion_irq() {
    if (!completion_irq_requested || !active || busy || queue.pending() ||
        completion_irq_teardown_unconfirmed || completion_irq_active || !identity_present()) return false;
    const auto flags = X86::save_and_disable_interrupts();
    completion_guard = Platform::DeviceIrqGuard{};
    completion_hint = CompletionIrq::Hint{};
    completion_irq_fault = false;
    bool ok = queue.set_completion_interrupts(false) &&
              completion_msix.prepare(transport.registry_id, 0, handle_completion_irq, nullptr);
    if (ok) ok = set_completion_route(completion_msix.index());
    if (ok) {
        completion_irq_active = true;
        ok = completion_msix.enable();
    }
    if (!ok) stop_completion_irq(identity_present());
    X86::restore_interrupts(flags);
    if (ok) log("[STORAGE-IRQ-FIXTURE] MSIX ACTIVE\r\n");
    else log("[STORAGE-IRQ-FIXTURE] MSIX SETUP REJECTED\r\n");
    return ok;
}
#endif

void isolate_unavailable_device() {
    active = false;
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    write_authorized = false;
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    update_authority.unbind();
    update_mode = UpdatePolicy::Mode::Off;
#endif
#endif
    if (quarantined) return;
    transport_enabled = false;
    quarantined = true;
    // No MMIO, reset or PCI configuration writes to an unavailable identity.
#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    stop_completion_irq(false);
#endif
    queue.release_after_reset(false);
    request_buffer.quarantine();
    VirtioPCI::release_binding(transport, false, true);
    log("[VIRTIO-BLK] DEVICE IDENTITY LOST; DMA RETAINED\r\n");
}

bool shutdown(bool failed = true) {
    active = false;
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    write_authorized = false;
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    update_authority.unbind();
    update_mode = UpdatePolicy::Mode::Off;
#endif
#endif
    if (quarantined) return false;
    bool confirmed = true;
    if (transport_enabled) {
        if (!identity_present()) {
            isolate_unavailable_device();
            return false;
        }
#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
        const bool irq_quiet = stop_completion_irq(true);
        if (!identity_present()) {
            isolate_unavailable_device();
            return false;
        }
#endif
        const bool reset_ok = VirtioPCI::reset(transport);
        if (!identity_present()) {
            isolate_unavailable_device();
            return false;
        }
        PCI::write16(device, 4, uint16_t(transport.original_command & ~4u));
        const uint16_t command = PCI::read16(device, 4);
        confirmed = reset_ok && command != UINT16_MAX && !(command & 4u);
#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
        confirmed = CompletionIrq::release_allowed(irq_quiet, confirmed);
        if (!irq_quiet) log("[STORAGE-IRQ-FIXTURE] IRQ TEARDOWN UNCONFIRMED; DMA RETAINED\r\n");
#endif
#if defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
        if (withhold_async_reset_confirmation) {
            withhold_async_reset_confirmation = false;
            if (confirmed) {
                confirmed = false;
                log("[STORAGE-WAIT-FAULT] RESET CONFIRMATION WITHHELD\r\n");
            }
        }
#endif
#if defined(YUANXIANGOS_PCI_CHANGE_FIXTURE) && defined(__x86_64__)
        if (withhold_next_stop_confirmation) {
            withhold_next_stop_confirmation = false;
            if (!failed && confirmed) {
                confirmed = false;
                log("[PCI-CHANGE-FIXTURE] ACTIVE RESET CONFIRMATION WITHHELD\r\n");
            }
        }
#endif
#if defined(YUANXIANGOS_VIRTIO_RESET_FAULT_FIXTURE)
        // Simulate loss of reset confirmation after performing the real
        // hardware reset and disabling bus mastering. Never leave DMA
        // deliberately running merely to exercise the quarantine path.
        if (!failed && registered_id && confirmed) {
            confirmed = false;
            log("[VIRTIO-RESET-FAULT] RESET CONFIRMATION WITHHELD\r\n");
        }
#endif
        transport_enabled = false;
    }
    const bool queue_released = queue.release_after_reset(confirmed);
    const bool buffer_released = request_buffer.release_after_quiesce(confirmed);
    if (!confirmed || !queue_released || !buffer_released) {
        request_buffer.quarantine();
        quarantined = true;
        VirtioPCI::release_binding(transport, false, true);
        log("[VIRTIO-BLK] DMA resources quarantined\r\n");
        return false;
    }
    VirtioPCI::release_binding(transport, true, failed);
    transport = {};
    capacity = 0;
    features = 0;
    media_read_only = false;
    return true;
}

bool fail(const char* reason) {
    log(reason);
    shutdown();
    return false;
}

Result fatal_request(Result result) {
    log("[VIRTIO-BLK] Request transport failed\r\n");
    shutdown();
    busy = false;
    return result;
}

bool backend_ready(void*) { return ready(); }

Result submit_request(uint32_t type, uint64_t lba, uint32_t count,
                      void* destination, const void* source) {
    if (!ready()) return Result::DeviceFailed;
    if (busy) return Result::Busy;
    const bool reading = type == P::RequestRead;
    const bool writing = type == P::RequestWrite;
    const bool flushing = type == P::RequestFlush;
    if (!reading && !writing && !flushing) return Result::Unsupported;
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    if (!reading && (!write_authorized || media_read_only)) return Result::ReadOnly;
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    if (writing && !update_authority.permits(capacity, lba, count)) return Result::OutOfRange;
#else
    if (writing && !WritePolicy::permits(capacity, lba, count)) return Result::OutOfRange;
#endif
    if (flushing && !(features & P::FeatureFlush)) return Result::Unsupported;
#else
    if (!reading) return Result::ReadOnly;
#endif
    if (flushing) {
        if (lba || count || destination || source) return Result::InvalidArgument;
    } else if (!count || count > MaxTransferSectors ||
               (reading && !destination) || (writing && !source)) {
        return Result::InvalidArgument;
    }
    uint64_t observed_capacity = 0;
    uint32_t observed_block_size = 0;
    // No dynamic resize support: invalidate this device rather than using stale geometry.
    if (!read_geometry(observed_capacity, observed_block_size) || observed_capacity != capacity || observed_block_size != P::SectorBytes) {
        return fatal_request(Result::DeviceFailed);
    }
    if (!flushing && (lba >= capacity || uint64_t(count) > capacity - lba)) return Result::OutOfRange;
    busy = true;
    auto* buffer = reinterpret_cast<volatile uint8_t*>(request_buffer.cpu_address());
    auto* header = reinterpret_cast<volatile P::RequestHeader*>(buffer + P::HeaderOffset);
    const uint32_t bytes = count * P::SectorBytes;
    header->type = type;
    header->reserved = 0;
    header->sector = lba;
    const auto* input = static_cast<const uint8_t*>(source);
    for (uint32_t i = 0; i < bytes; ++i)
        buffer[P::DataOffset + i] = writing ? input[i] : 0;
    buffer[P::StatusOffset] = P::StatusPending;
    DmaBuffer::barrier();
    // READ: device writes data and status. WRITE: device reads data.
    // FLUSH: header and status only, with no zero-length data descriptor.
    if (!queue.descriptor(0, request_buffer, P::HeaderOffset, sizeof(P::RequestHeader), false, true, 1))
        return fatal_request(Result::DeviceFailed);
    if (flushing) {
        if (!queue.descriptor(1, request_buffer, P::StatusOffset, 1, true, false))
            return fatal_request(Result::DeviceFailed);
    } else {
        if (!queue.descriptor(1, request_buffer, P::DataOffset, bytes, reading, true, 2) ||
            !queue.descriptor(2, request_buffer, P::StatusOffset, 1, true, false))
            return fatal_request(Result::DeviceFailed);
    }
    if (!queue.submit(transport, 0)) return fatal_request(Result::DeviceFailed);
    const Platform::MonotonicDeadline deadline(1000);
    for (uint32_t spin = 0; spin < 40000000u; ++spin) {
        // Periodically verify identity during long hardware waits, without
        // performing a PCI configuration transaction on every spin.
        if ((spin & 0xffu) == 0 && !identity_present()) {
            isolate_unavailable_device();
            busy = false;
            return Result::DeviceFailed;
        }
        if (transport.common->device_status & 0xc0u) return fatal_request(Result::DeviceFailed);
        uint32_t used = 0;
#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
        const auto completed = queue.poll(transport, used, !completion_irq_active);
#else
        const auto completed = queue.poll(transport, used);
#endif
        if (completed == SplitQueue::Completion::Invalid) return fatal_request(Result::DeviceFailed);
        if (completed == SplitQueue::Completion::Complete) {
            if (!identity_present()) {
                isolate_unavailable_device();
                busy = false;
                return Result::DeviceFailed;
            }
            DmaBuffer::barrier();
            const uint8_t status = buffer[P::StatusOffset];
            if (!used || status == P::StatusPending) return fatal_request(Result::DeviceFailed);
            if (status == P::StatusIoError || status == P::StatusUnsupported) {
                busy = false;
                return status == P::StatusIoError ? Result::IoError : Result::Unsupported;
            }
            const uint32_t expected_used = reading ? bytes + 1u : 1u;
            if (status != P::StatusOk || used != expected_used) return fatal_request(Result::DeviceFailed);
            if (reading) {
                auto* output = static_cast<uint8_t*>(destination);
                for (uint32_t i = 0; i < bytes; ++i) output[i] = buffer[P::DataOffset + i];
            }
            busy = false;
            return Result::Ok;
        }
        if (deadline.expired()) break;
        asm volatile("pause" ::: "memory");
    }
    return fatal_request(Result::Timeout);
}

#if defined(__x86_64__)
// Single outstanding asynchronous read, sharing the existing DMA queue.
// Retain busy until collection or confirmed cancellation. No user pointers.
ReadCompletion async_read;
ReadTicket async_ticket{};
ReadNotification read_notification = nullptr;
uint32_t async_start = 0;
uint32_t async_polls = 0;

void notify_async(const ReadTicket& ticket) {
    if (read_notification) read_notification(ticket);
}

void finish_async(Result result, bool quiesced) {
    const auto ticket = async_ticket;
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    if (completion_irq_active) {
        const auto flags = X86::save_and_disable_interrupts();
        const bool hinted = completion_hint.pending(ticket.sequence);
        const bool safe = !completion_irq_fault && queue.set_completion_interrupts(false) &&
                          completion_hint.retire(ticket.sequence);
        if (safe && quiesced && result == Result::Ok) {
            if (hinted) ++completion_irq_verified;
            else ++completion_poll_verified;
        }
        X86::restore_interrupts(flags);
        if (!safe) {
            quiesced = shutdown();
            result = Result::DeviceFailed;
            if (registered_id) BlockDevice::detach(registered_id, backend_operations, nullptr);
        }
    }
#endif
    if (!async_read.finish(ticket, result, quiesced)) return;
    if (async_read.state() == ReadState::Empty) {
        async_ticket = {};
        busy = false;
    }
    notify_async(ticket);
}

void fail_async(Result result) {
#if defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
    if (withhold_async_completion) {
        withhold_async_completion = false;
        if (result == Result::Timeout) log("[STORAGE-WAIT-FAULT] COMPLETION TIMEOUT OBSERVED\r\n");
    }
#endif
    const bool confirmed = shutdown();
#if defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
    withhold_async_reset_confirmation = false;
#endif
    // Invalidate the logical attachment on both confirmed reset and
    // quarantine. A subsequent rebind must acquire a new media generation.
    if (registered_id) BlockDevice::detach(registered_id, backend_operations, nullptr);
    finish_async(result, confirmed);
}
#endif
Result backend_read(void*, uint64_t lba, uint32_t count, void* destination) {
    return submit_request(P::RequestRead, lba, count, destination, nullptr);
}

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
Result backend_write(void*, uint64_t lba, uint32_t count, const void* source) {
    return submit_request(P::RequestWrite, lba, count, nullptr, source);
}

Result backend_flush(void*) {
    return submit_request(P::RequestFlush, 0, 0, nullptr, nullptr);
}

bool authorize_fixture() {
    const auto* boot = Boot::info();
    const char* command_line = boot && (boot->flags & (1u << 2)) && boot->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    #if defined(YUANXIANGOS_UPDATE_EXECUTION_FIXTURE)
    namespace E = Services::Update::ExecutionBootPolicy;
    update_mode = E::storage_mode(E::parse(command_line));
#else
    update_mode = UpdatePolicy::parse(command_line);
#endif
    const bool requested = UpdatePolicy::permits_write(update_mode);
    const bool flush_supported = (features & P::FeatureFlush) != 0;
    if (!UpdateLayout::authorized(true, requested, media_read_only, flush_supported, capacity, true)) return false;
    uint8_t signature[UpdateLayout::SectorBytes]{};
    if (backend_read(nullptr, UpdateLayout::SignatureSector, 1, signature) != Result::Ok) return false;
    return UpdateLayout::valid_signature(signature, sizeof(signature));
#else
    const bool requested = WritePolicy::requested(command_line);
    const bool flush_supported = (features & P::FeatureFlush) != 0;
    if (!WritePolicy::authorized(true, requested, media_read_only, flush_supported, capacity, true)) return false;
    uint8_t signature[WritePolicy::SectorBytes]{};
    if (backend_read(nullptr, WritePolicy::SignatureSector, 1, signature) != Result::Ok) return false;
    return WritePolicy::valid_signature(signature, sizeof(signature));
#endif
}
#endif
}

#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
bool fixture_grant_update_candidate(Services::Update::Journal& journal) {
    return write_authorized && ready() && update_authority.grant(journal);
}
void fixture_revoke_update_candidate() {
    update_authority.revoke();
}
#endif

bool ready() {
    if (!active || !transport.common || quarantined) return false;
    if (!identity_present()) {
        isolate_unavailable_device();
        return false;
    }
    const uint8_t status = transport.common->device_status;
    return (status & 4u) && !(status & 0xc0u);
}

void service_presence() {
#if defined(__x86_64__)
    // Quarantined asynchronous requests retain DMA ownership, but must
    // not prevent invalidation of the logical block attachment.
    if (busy && async_read.state() != ReadState::Quarantined) return;
#else
    if (busy) return;
#endif
    if (active && !identity_present()) isolate_unavailable_device();
    // Detach only outside an outstanding BlockDevice request. The ready
    // callback already rejects access when the device is isolated.
    if (quarantined && registered_id)
        BlockDevice::detach(registered_id, backend_operations, nullptr);
}

DeviceId device_id() { return registered_id; }

#if defined(__x86_64__)
Result submit_read(DeviceId id, MediaGeneration media, uint64_t lba,
                   uint32_t sectors, ReadTicket& ticket) {
    ticket = {};
    if (!id || id != registered_id) return Result::NoDevice;
    if (!media || !sectors || sectors > MaxTransferSectors) return Result::InvalidArgument;
    if (busy) return Result::Busy;
    if (!BlockDevice::media_current(id, media) || !ready()) return Result::DeviceFailed;
    if (lba >= capacity || uint64_t(sectors) > capacity - lba) return Result::OutOfRange;
    uint64_t observed_capacity = 0;
    uint32_t observed_size = 0;
    if (!read_geometry(observed_capacity, observed_size) ||
        observed_capacity != capacity || observed_size != SectorBytes) {
        shutdown();
        return Result::DeviceFailed;
    }
    if (!async_read.reserve(id, media, sectors, async_ticket)) return Result::Busy;
    busy = true;
    const uint32_t bytes = sectors * SectorBytes;
    auto* buffer = reinterpret_cast<volatile uint8_t*>(request_buffer.cpu_address());
    auto* header = reinterpret_cast<volatile P::RequestHeader*>(buffer + P::HeaderOffset);
    header->type = P::RequestRead;
    header->reserved = 0;
    header->sector = lba;
    for (uint32_t i = 0; i < bytes; ++i) buffer[P::DataOffset + i] = 0;
    buffer[P::StatusOffset] = P::StatusPending;
    DmaBuffer::barrier();
    if (!queue.descriptor(0, request_buffer, P::HeaderOffset, sizeof(P::RequestHeader), false, true, 1) ||
        !queue.descriptor(1, request_buffer, P::DataOffset, bytes, true, true, 2) ||
        !queue.descriptor(2, request_buffer, P::StatusOffset, 1, true, false)) {
        async_read.cancel(async_ticket);
        async_ticket = {};
        shutdown();
        busy = false;
        return Result::DeviceFailed;
    }
    if (!async_read.publish(async_ticket)) {
        async_read.cancel(async_ticket);
        async_ticket = {};
        shutdown();
        busy = false;
        return Result::DeviceFailed;
    }
    async_start = static_cast<uint32_t>(Platform::ClockSource::milliseconds());
    async_polls = 0;
    ticket = async_ticket;
    // submit() can fail after publishing the available index. Never release
    // ownership without reset confirmation in that case.
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    const auto flags = X86::save_and_disable_interrupts();
    bool armed = true;
    if (completion_irq_active) {
        completion_guard.service_checkpoint();
        completion_last_scan = async_start;
        const bool suppress = completion_irq_suppress_next;
        completion_irq_suppress_next = false;
        armed = completion_hint.arm(async_ticket.sequence) &&
                queue.set_completion_interrupts(!suppress);
    }
    const bool submitted = armed && queue.submit(transport, 0);
    X86::restore_interrupts(flags);
    if (!submitted) fail_async(Result::DeviceFailed);
#else
    if (!queue.submit(transport, 0)) fail_async(Result::DeviceFailed);
#endif
    return Result::Ok;
}

uint64_t read_wake_delay_ns(uint64_t now_ns) {
    const auto state=async_read.state();
    if (state!=ReadState::Submitted && state!=ReadState::Abandoned)
        return UINT64_MAX;
    const bool clock_valid = now_ns != UINT64_MAX;
    const uint32_t now = clock_valid ? static_cast<uint32_t>(now_ns / 1000000ULL) : async_start;
    bool pending = false, fault = false;
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    const auto flags = X86::save_and_disable_interrupts();
    pending = completion_hint.pending(async_ticket.sequence);
    fault = completion_irq_fault;
    X86::restore_interrupts(flags);
#endif
    return CompletionIrq::wake_delay(true, pending, fault, clock_valid, now - async_start, async_polls);
}

void service_read_completion() {
    const auto current = async_read.state();
    if (current != ReadState::Submitted && current != ReadState::Abandoned) return;
    if (!identity_present()) {
        isolate_unavailable_device();
        finish_async(Result::DeviceFailed, false);
        return;
    }
    if (!active || !transport.common || (transport.common->device_status & 0xc0u)) {
        fail_async(Result::DeviceFailed);
        return;
    }
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    const auto irq_flags = X86::save_and_disable_interrupts();
    const bool irq_mode = completion_irq_active;
    const bool irq_fault = completion_irq_fault;
    const bool hinted = completion_hint.pending(async_ticket.sequence);
    const uint32_t scan_now = static_cast<uint32_t>(Platform::ClockSource::milliseconds());
    if (irq_mode) completion_guard.service_checkpoint();
    const bool defer_scan = irq_mode && !irq_fault && !hinted &&
        scan_now - completion_last_scan < 10u && scan_now - async_start < 1000u &&
        async_polls < 39999999u;
    if (!defer_scan) completion_last_scan = scan_now;
    X86::restore_interrupts(irq_flags);
    if (irq_fault) {
        fail_async(Result::DeviceFailed);
        return;
    }
    if (defer_scan) {
        ++async_polls;
        return;
    }
#endif
    uint32_t used = 0;
    #if defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
    // Suppress observation, not hardware execution. The ordinary bounded
    // timeout path still performs a real reset and disables bus mastering.
    const auto completion = withhold_async_completion ? SplitQueue::Completion::Waiting :
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
                            queue.poll(transport, used, !irq_mode);
#else
                            queue.poll(transport, used);
#endif
#else
    const auto completion = queue.poll(transport, used);
#endif
    if (completion == SplitQueue::Completion::Invalid) {
        fail_async(Result::DeviceFailed);
        return;
    }
    if (completion == SplitQueue::Completion::Waiting) {
        const uint32_t now = static_cast<uint32_t>(Platform::ClockSource::milliseconds());
        if (++async_polls >= 40000000u ||
            Platform::MonotonicDeadline::elapsed_at_least(async_start, now, 1000))
            fail_async(Result::Timeout);
        return;
    }
    if (!identity_present()) {
        isolate_unavailable_device();
        finish_async(Result::DeviceFailed, false);
        return;
    }
    ReadState state;
    Result result;
    uint32_t bytes = 0;
    if (!async_read.inspect(async_ticket, state, result, bytes)) {
        fail_async(Result::DeviceFailed);
        return;
    }
    DmaBuffer::barrier();
    const auto* buffer = reinterpret_cast<const volatile uint8_t*>(request_buffer.cpu_address());
    const uint8_t status = buffer[P::StatusOffset];
    if (!used || status == P::StatusPending) {
        fail_async(Result::DeviceFailed);
        return;
    }
    if (status == P::StatusIoError || status == P::StatusUnsupported) {
        finish_async(status == P::StatusIoError ? Result::IoError : Result::Unsupported, true);
        return;
    }
    if (status != P::StatusOk || used != bytes + 1u) {
        fail_async(Result::DeviceFailed);
        return;
    }
    uint64_t observed_capacity = 0;
    uint32_t observed_size = 0;
    if (!read_geometry(observed_capacity, observed_size) ||
        observed_capacity != capacity || observed_size != SectorBytes) {
        fail_async(Result::DeviceFailed);
        return;
    }
    finish_async(Result::Ok, true);
}

bool inspect_read(const ReadTicket& ticket, ReadState& state, Result& result, uint32_t& bytes) {
    return async_read.inspect(ticket, state, result, bytes);
}

Result collect_read(const ReadTicket& ticket, void* destination, uint32_t buffer_bytes) {
    ReadState state;
    Result result;
    uint32_t bytes = 0;
    if (!async_read.inspect(ticket, state, result, bytes)) return Result::InvalidArgument;
    if (state == ReadState::Quarantined) return Result::DeviceFailed;
    if (state != ReadState::Completed) return Result::Busy;
    if (result == Result::Ok) {
        if (!destination || buffer_bytes < bytes) return Result::InvalidArgument;
        if (!BlockDevice::media_current(ticket.device, ticket.media) || !ready()) {
            result = Result::DeviceFailed;
        } else {
            const auto* buffer = reinterpret_cast<const volatile uint8_t*>(request_buffer.cpu_address());
            auto* output = static_cast<uint8_t*>(destination);
            for (uint32_t i = 0; i < bytes; ++i) output[i] = buffer[P::DataOffset + i];
        }
    }
    if (!async_read.retire(ticket)) return Result::DeviceFailed;
    async_ticket = {};
    busy = false;
    return result;
}

bool cancel_read(const ReadTicket& ticket) {
    if (!async_read.cancel(ticket)) return false;
    if (async_read.state() == ReadState::Empty) {
        async_ticket = {};
        busy = false;
    }
    return true;
}

#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
bool configure_completion_irq_from_boot() {
    const auto* boot = Boot::info();
    const char* cursor = boot && (boot->flags & (1u << 2)) && boot->cmdline
        ? reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline)) : nullptr;
    if (!cursor) return false;
    constexpr char prefix[] = "yuanxiangos.storage_irq";
    constexpr char option[] = "yuanxiangos.storage_irq=msix";
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    unsigned matches = 0;
    while (*cursor) {
        while (space(*cursor)) ++cursor;
        const char* token = cursor;
        unsigned length = 0;
        while (*cursor && !space(*cursor)) { ++cursor; ++length; }
        if (length < sizeof(prefix) - 1) continue;
        unsigned i = 0;
        while (i < sizeof(prefix) - 1 && token[i] == prefix[i]) ++i;
        if (i != sizeof(prefix) - 1) continue;
        if (length != sizeof(option) - 1) return false;
        while (i < length && token[i] == option[i]) ++i;
        if (i != length || ++matches != 1u) return false;
    }
    if (matches != 1u) return false;
    completion_irq_requested = true;
    if (start_completion_irq()) return true;
    if (completion_irq_teardown_unconfirmed) shutdown();
    return false;
}

bool fixture_suppress_next_completion_irq() {
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = completion_irq_active && !completion_irq_fault && !busy &&
                    !completion_hint.active() && !completion_irq_suppress_next;
    if (ok) completion_irq_suppress_next = true;
    X86::restore_interrupts(flags);
    return ok;
}

bool fixture_verify_completion_irq() {
    const auto flags = X86::save_and_disable_interrupts();
    const uint32_t events = completion_irq_events;
    const uint32_t verified = completion_irq_verified;
    const uint32_t polled = completion_poll_verified;
    const bool ok = completion_irq_active && !completion_irq_fault && !busy &&
        !completion_hint.active() && !completion_irq_suppress_next &&
        verified >= 128u && events >= verified && polled >= 1u;
    X86::restore_interrupts(flags);
    log("[STORAGE-IRQ-FIXTURE] events="); log_hex(events); log("\r\n");
    log("[STORAGE-IRQ-FIXTURE] verified="); log_hex(verified); log("\r\n");
    log("[STORAGE-IRQ-FIXTURE] polling="); log_hex(polled); log("\r\n");
    if (ok && !completion_irq_reported) {
        completion_irq_reported = true;
        log("[STORAGE-IRQ-FIXTURE] HARDWARE COMPLETION AND MISSING IRQ FALLBACK PASS\r\n");
    }
    return ok;
}
#endif

#if defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
bool fixture_withhold_read_completion(bool withhold_reset) {
    if (busy || queue.pending() || !active || !transport_enabled ||
        quarantined || !identity_present() || withhold_async_completion ||
        withhold_async_reset_confirmation || async_read.state()!=ReadState::Empty) return false;
    withhold_async_completion = true;
    withhold_async_reset_confirmation = withhold_reset;
    return true;
}
#endif

ReadNotification set_read_notification(ReadNotification notification) {
    const auto previous = read_notification;
    read_notification = notification;
    return previous;
}
#endif

#if defined(YUANXIANGOS_PCI_CHANGE_FIXTURE) && defined(__x86_64__)
bool fixture_withhold_next_stop_confirmation() {
    if (busy || queue.pending() || !active || !transport_enabled ||
        quarantined || !identity_present() || withhold_next_stop_confirmation) return false;
    withhold_next_stop_confirmation = true;
    return true;
}

bool fixture_inject_identity_loss(bool changed) {
    if (busy || queue.pending() || !active || !transport_enabled || quarantined ||
        !identity_present() || !transport.registry_id || !request_buffer.published()) return false;
    // Quiesce real hardware before injecting an identity observation.
    // Keep DMA allocations for the actual isolation path to quarantine.
    if (!VirtioPCI::reset(transport) || !identity_present()) return false;
    PCI::write16(device, 4, uint16_t(transport.original_command & ~4u));
    const uint16_t command = PCI::read16(device, 4);
    if (command == UINT16_MAX || (command & 4u) || !identity_present()) return false;
    if (changed) {
        PCIDevice replacement = device;
        replacement.device ^= 1u;
        if (!Platform::devices().observe_presence(transport.registry_id, &replacement)) return false;
    } else if (!Platform::devices().observe_presence(transport.registry_id, nullptr)) return false;
    log(changed ? "[PCI-CHANGE-FIXTURE] SYNTHETIC CHANGED IDENTITY OBSERVATION\r\n" :
                  "[PCI-CHANGE-FIXTURE] SYNTHETIC MISSING IDENTITY OBSERVATION\r\n");
    return true;
}
#endif

bool stop() {
    if (busy || quarantined) return false;
    if (registered_id && !BlockDevice::detach(registered_id, backend_operations, nullptr)) return false;
    if (!shutdown(false)) return false;
    log("[VIRTIO-BLK] STOPPED AND DMA RELEASED\r\n");
    return true;
}

bool initialize() {
    if (ready()) return true;
    if (active || quarantined || busy || queue.allocated() || request_buffer.ready()) return false;
    if (registered_id && !identity_bound) return false;
    if (!Memory::PhysicalMemory::ready() || !Clock::ready()) return false;
    PCIDevice devices[64]{};
    const uint32_t count = PCI::find_class_devices(0x01, devices, 64);
    bool discovered = false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& candidate = devices[i];
        if (candidate.vendor != P::Vendor || candidate.device != P::ModernDevice) continue;
        if (identity_bound && !same_device(candidate, bound_device)) continue;
        if (!VirtioPCI::discover(candidate, transport, P::ModernDevice)) continue;
        device = candidate;
        discovered = true;
        break;
    }
    if (!discovered) return false;
    PCI::write16(device, 4, uint16_t((transport.original_command | 0x402u) & ~4u));
    transport_enabled = true;
    if ((PCI::read16(device, 4) & 0x406u) != 0x402u) return fail("[VIRTIO-BLK] PCI command rejected\r\n");
    // Accept the host read-only and logical block size features when offered.
    // The guest policy always remains read-only in this initial implementation.
    uint32_t optional_features = P::FeatureReadOnly | P::FeatureBlockSize;
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    optional_features |= P::FeatureFlush;
#endif
    if (!VirtioPCI::negotiate(transport, 1, 0, optional_features, &features))
        return fail("[VIRTIO-BLK] Feature negotiation failed\r\n");
    media_read_only = (features & P::FeatureReadOnly) != 0;
    uint32_t block_size = 0;
    if (!read_geometry(capacity, block_size) || !capacity || block_size != P::SectorBytes)
        return fail("[VIRTIO-BLK] Unsupported media geometry\r\n");
    if (!queue.configure(transport, P::RequestQueue, 3) || !request_buffer.allocate(P::BufferBytes) || !request_buffer.publish())
        return fail("[VIRTIO-BLK] Queue or DMA initialization failed\r\n");
    DmaBuffer::barrier();
    PCI::write16(device, 4, uint16_t(transport.original_command | 0x406u));
    if ((PCI::read16(device, 4) & 0x406u) != 0x406u) return fail("[VIRTIO-BLK] Bus mastering rejected\r\n");
    transport.common->device_status = 15;
    if (transport.common->device_status != 15) return fail("[VIRTIO-BLK] DRIVER_OK rejected\r\n");
    if (!VirtioPCI::activate_binding(transport)) return fail("[VIRTIO-BLK] Device binding activation failed\r\n");
    active = true;
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    write_authorized = authorize_fixture();
    // Signature I/O failure may have stopped or quarantined the device.
    if (!ready()) return false;
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    log(write_authorized ? "[UPDATE-STORAGE-FIXTURE] MEDIA AUTHORIZED\r\n" :
                          "[UPDATE-STORAGE-FIXTURE] MEDIA READ ONLY\r\n");
#else
    log(write_authorized ? "[BLOCK-WRITE-FIXTURE] AUTHORIZED\r\n" :
                          "[BLOCK-WRITE-FIXTURE] AUTHORIZATION REJECTED\r\n");
#endif
    const Geometry geometry{capacity, P::SectorBytes, MaxTransferSectors,
                            !write_authorized, write_authorized};
#else
    const Geometry geometry{capacity, P::SectorBytes, MaxTransferSectors, true, false};
#endif
    if (registered_id) {
        if (!BlockDevice::reattach(registered_id, geometry, backend_operations, nullptr))
            return fail("[VIRTIO-BLK] Device reattachment rejected\r\n");
        log("[VIRTIO-BLK] ORIGINAL DEVICE ID REATTACHED\r\n");
    } else {
        registered_id = BlockDevice::register_device("virtio-blk0", geometry, backend_operations, nullptr);
        if (!registered_id) return fail("[VIRTIO-BLK] Device registration failed\r\n");
        bound_device = device;
        identity_bound = true;
    }
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    if (write_authorized) {
        DeviceInfo info{};
        if (!BlockDevice::inspect(registered_id, info) ||
            !update_authority.bind(registered_id, info.generation, update_mode)) {
            BlockDevice::detach(registered_id, backend_operations, nullptr);
            return fail("[UPDATE-STORAGE-FIXTURE] AUTHORITY BIND FAILED\r\n");
        }
    }
#endif
    log("[VIRTIO-BLK] Capacity sectors="); log_hex(capacity); log("\r\n");
    log(media_read_only ? "[VIRTIO-BLK] HOST MEDIA READ ONLY\r\n" : "[VIRTIO-BLK] HOST MEDIA WRITABLE\r\n");
#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE) || defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
    if (write_authorized) log("[UPDATE-STORAGE-FIXTURE] JOURNAL ONLY DEFAULT\r\n");
#else
    if (write_authorized) log("[BLOCK-WRITE-FIXTURE] RESTRICTED DATA RANGE ACTIVE\r\n");
#endif
    else
#endif
        log("[VIRTIO-BLK] GUEST READ ONLY POLICY ACTIVE\r\n");
    log("[VIRTIO-BLK] Platform DMA and SplitQueue ACTIVE\r\n");
    log("[VIRTIO-BLK] MODERN PCI READY\r\n");
#if defined(__x86_64__) && defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    if (completion_irq_requested && !start_completion_irq()) {
        BlockDevice::detach(registered_id, backend_operations, nullptr);
        shutdown();
        return false;
    }
#endif
    return true;
}

}
