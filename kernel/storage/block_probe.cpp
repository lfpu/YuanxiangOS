#include "block_probe.h"
#include "block_device.h"
#include "virtio_blk.h"
#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
#include "../process/storage_wait_probe.h"
#endif
#include "../boot/boot_info.h"
#include "../memory/physical_memory.h"
#include "../platform/device_registry.h"
#include "../port.h"

namespace YuanxiangOS::Storage::Probe {
namespace {
constexpr uint64_t FixtureSectors = 8192;
uint8_t buffer[MaxTransferSectors * SectorBytes];

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

bool requested() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2)) || !info->cmdline) return false;
    const char* cursor = reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline));
    constexpr char option[] = "yuanxiangos.block_probe=1";
    unsigned matches = 0;
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (*cursor) {
        while (space(*cursor)) ++cursor;
        if (!*cursor) break;
        const char* token = cursor;
        unsigned length = 0;
        while (*cursor && !space(*cursor)) { ++cursor; ++length; }
        if (length != sizeof(option) - 1) continue;
        unsigned i = 0;
        while (i < length && token[i] == option[i]) ++i;
        if (i == length) ++matches;
    }
    return matches == 1;
}

uint8_t expected_byte(uint64_t sector, uint32_t offset) {
    return static_cast<uint8_t>(sector * 17u + (sector >> 8u) * 13u + offset * 29u + (offset >> 8u) * 7u + 0x5au);
}

bool verify_read(DeviceId id, uint64_t lba, uint32_t count) {
    for (auto& byte : buffer) byte = 0xcc;
    if (BlockDevice::read(id, lba, count, buffer, sizeof(buffer)) != Result::Ok) return false;
    const uint32_t bytes = count * SectorBytes;
    for (uint32_t i = 0; i < bytes; ++i)
        if (buffer[i] != expected_byte(lba + i / SectorBytes, i % SectorBytes)) return false;
    for (uint32_t i = bytes; i < sizeof(buffer); ++i)
        if (buffer[i] != 0xcc) return false;
    return true;
}

#if defined(__x86_64__) && !defined(YUANXIANGOS_VIRTIO_RESET_FAULT_FIXTURE)
uint32_t read_notifications = 0;
VirtioBlk::ReadTicket notified_ticket{};

void read_completed(const VirtioBlk::ReadTicket& ticket) {
    ++read_notifications;
    notified_ticket = ticket;
}

bool async_read_test(DeviceId id, MediaGeneration media) {
    namespace B = VirtioBlk;
    const auto baseline = Memory::PhysicalMemory::stats();
    B::ReadTicket previous{};
    bool ok = true;
    read_notifications = 0;
    const auto previous_notification = B::set_read_notification(read_completed);
    for (uint32_t round = 0; ok && round < 160; ++round) {
        const uint64_t lba = (uint64_t(round) * 97u) % (FixtureSectors - 8);
        B::ReadTicket ticket{}, rejected{};
        for (auto& byte : buffer) byte = 0xcc;
        ok = B::submit_read(id, media, lba, 8, ticket) == Result::Ok;
        if (!ok) break;
        ok = ticket.device == id && ticket.media == media && ticket.sequence > previous.sequence;
        B::ReadState state;
        Result result;
        uint32_t bytes = 0;
        ok = ok && B::inspect_read(ticket, state, result, bytes) &&
             state == B::ReadState::Submitted && bytes == sizeof(buffer);
        ok = ok && B::submit_read(id, media, lba, 1, rejected) == Result::Busy &&
             BlockDevice::read(id, lba, 1, buffer, sizeof(buffer)) == Result::Busy &&
             !B::stop();
        if (previous.sequence) {
            ok = ok && !B::cancel_read(previous) &&
                 !B::inspect_read(previous, state, result, bytes);
        }
        const bool cancel = (round & 1u) != 0;
        if (cancel) {
            ok = ok && B::cancel_read(ticket) &&
                 B::inspect_read(ticket, state, result, bytes) && state == B::ReadState::Abandoned &&
                 B::submit_read(id, media, lba, 1, rejected) == Result::Busy;
        }
        const uint32_t before = read_notifications;
        for (uint32_t attempt = 0; attempt < 1000000u && read_notifications == before; ++attempt) {
            B::service_read_completion();
            asm volatile("pause" ::: "memory");
        }
        ok = ok && read_notifications == before + 1u &&
             notified_ticket.device == ticket.device && notified_ticket.media == ticket.media &&
             notified_ticket.sequence == ticket.sequence;
        if (cancel) {
            ok = ok && !B::inspect_read(ticket, state, result, bytes) && !B::cancel_read(ticket);
        } else {
            ok = ok && B::inspect_read(ticket, state, result, bytes) &&
                 state == B::ReadState::Completed && result == Result::Ok && bytes == sizeof(buffer);
            ok = ok && B::collect_read(ticket, buffer, sizeof(buffer) - 1u) == Result::InvalidArgument;
            for (auto byte : buffer) if (byte != 0xcc) ok = false;
            ok = ok && B::collect_read(ticket, buffer, sizeof(buffer)) == Result::Ok;
            for (uint32_t i = 0; i < sizeof(buffer); ++i)
                if (buffer[i] != expected_byte(lba + i / SectorBytes, i % SectorBytes)) ok = false;
            ok = ok && B::collect_read(ticket, buffer, sizeof(buffer)) == Result::InvalidArgument;
        }
        B::service_read_completion();
        ok = ok && read_notifications == before + 1u;
        if (!ok) B::cancel_read(ticket);
        previous = ticket;
    }
    B::set_read_notification(previous_notification);
    const auto after = Memory::PhysicalMemory::stats();
    return ok && read_notifications == 160 &&
           after.allocated_pages == baseline.allocated_pages && after.free_pages == baseline.free_pages &&
           verify_read(id, 0, 1);
}
#endif
bool inspect_binding(Platform::DeviceRecord& record) {
    unsigned matches = 0;
    for (uint32_t i = 0; i < Platform::devices().count(); ++i) {
        Platform::DeviceRecord candidate{};
        if (!Platform::devices().enumerate(i, candidate)) return false;
        if (candidate.driver != Platform::DriverKind::VirtioBlk) continue;
        record = candidate;
        ++matches;
    }
    return matches == 1;
}

#if defined(YUANXIANGOS_VIRTIO_RESET_FAULT_FIXTURE)
bool reset_fault_test(DeviceId id) {
    const uint32_t registered = BlockDevice::count();
    Platform::DeviceRecord original{};
    if (!inspect_binding(original) || original.state != Platform::DeviceState::Active ||
        !original.resource_count) return false;
    const auto baseline = Memory::PhysicalMemory::stats();
    if (VirtioBlk::stop() || VirtioBlk::ready() || VirtioBlk::device_id() != id) return false;
    Platform::DeviceRecord isolated{};
    if (!inspect_binding(isolated) || isolated.id != original.id ||
        isolated.state != Platform::DeviceState::Quarantined ||
        isolated.error != Platform::DeviceError::ResetUnconfirmed ||
        isolated.resource_count != original.resource_count) return false;
    for (uint32_t i = 0; i < original.resource_count; ++i) {
        const auto& a = original.resources[i];
        const auto& b = isolated.resources[i];
        if (a.base != b.base || a.length != b.length || a.bar != b.bar ||
            a.address64 != b.address64 || a.prefetchable != b.prefetchable) return false;
    }
    if (Platform::devices().resource_probe_allowed(original.pci) ||
        Platform::devices().begin_probe(original.id, Platform::DriverKind::VirtioBlk)) return false;
    log("[VIRTIO-RESET-FAULT] REGISTRY QUARANTINE PASS\r\n");
    DeviceInfo info{};
    if (!BlockDevice::inspect(id, info) || info.online || !info.geometry.read_only ||
        BlockDevice::count() != registered) return false;
    for (auto& byte : buffer) byte = 0xcc;
    if (BlockDevice::read(id, 0, 1, buffer, sizeof(buffer)) != Result::DeviceFailed) return false;
    for (auto byte : buffer) if (byte != 0xcc) return false;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        if (VirtioBlk::initialize() || VirtioBlk::stop() || VirtioBlk::ready() ||
            VirtioBlk::device_id() != id || BlockDevice::count() != registered) return false;
    }
    const auto retained = Memory::PhysicalMemory::stats();
    if (retained.allocated_pages != baseline.allocated_pages ||
        retained.free_pages != baseline.free_pages) return false;
    log("[VIRTIO-RESET-FAULT] DMA RETAINED AND REBIND DENIED PASS\r\n");
    return true;
}
#endif

bool lifecycle_test(DeviceId id) {
#if defined(YUANXIANGOS_VIRTIO_RESET_FAULT_FIXTURE)
    return reset_fault_test(id);
#else
    const uint32_t registered = BlockDevice::count();
    Platform::DeviceRecord original{};
    if (!inspect_binding(original) || original.state != Platform::DeviceState::Active) return false;
    const auto baseline = Memory::PhysicalMemory::stats();
    for (unsigned cycle = 0; cycle < 3; ++cycle) {
        if (!VirtioBlk::stop() || VirtioBlk::ready() || VirtioBlk::device_id() != id) return false;
        DeviceInfo info{};
        Platform::DeviceRecord stopped{};
        if (!BlockDevice::inspect(id, info) || info.online || BlockDevice::count() != registered) return false;
        if (!inspect_binding(stopped) || stopped.id != original.id ||
            stopped.state != Platform::DeviceState::Stopped || stopped.error != Platform::DeviceError::None) return false;
        const auto released = Memory::PhysicalMemory::stats();
        if (released.allocated_pages >= baseline.allocated_pages || released.free_pages <= baseline.free_pages) return false;
        for (auto& byte : buffer) byte = 0xcc;
        if (BlockDevice::read(id, 0, 1, buffer, sizeof(buffer)) != Result::DeviceFailed) return false;
        for (auto byte : buffer) if (byte != 0xcc) return false;
        if (!VirtioBlk::initialize() || !VirtioBlk::ready() || VirtioBlk::device_id() != id ||
            BlockDevice::count() != registered) return false;
        Platform::DeviceRecord restarted{};
        if (!inspect_binding(restarted) || restarted.id != original.id ||
            restarted.state != Platform::DeviceState::Active || restarted.error != Platform::DeviceError::None ||
            restarted.resource_count != original.resource_count) return false;
        for (uint32_t i = 0; i < original.resource_count; ++i) {
            const auto& a = original.resources[i];
            const auto& b = restarted.resources[i];
            if (a.base != b.base || a.length != b.length || a.bar != b.bar ||
                a.address64 != b.address64 || a.prefetchable != b.prefetchable) return false;
        }
        const auto restored = Memory::PhysicalMemory::stats();
        if (restored.allocated_pages != baseline.allocated_pages || restored.free_pages != baseline.free_pages) return false;
        if (!BlockDevice::inspect(id, info) || !info.online || !info.geometry.read_only ||
            !verify_read(id, 0, 1) || !verify_read(id, FixtureSectors - 8, 8)) return false;
        if (BlockDevice::write(id, 0, 1, buffer, sizeof(buffer)) != Result::ReadOnly ||
            BlockDevice::flush(id) != Result::ReadOnly) return false;
        log("[BLOCK-PROBE] STOP REBIND CYCLE PASS\r\n");
    }
    log("[BLOCK-PROBE] STABLE IDS AND DMA RECLAMATION PASS\r\n");
    return true;
#endif
}

bool test() {
    const DeviceId id = VirtioBlk::device_id();
    DeviceInfo info{};
    if (!id || !VirtioBlk::ready() || !BlockDevice::inspect(id, info) || !info.online ||
        info.geometry.sector_count != FixtureSectors || info.geometry.sector_bytes != SectorBytes ||
        info.geometry.max_transfer_sectors != MaxTransferSectors || !info.geometry.read_only ||
        info.geometry.flush_supported) return false;
    log("[BLOCK-PROBE] GEOMETRY PASS\r\n");
    if (!verify_read(id, 0, 1) || !verify_read(id, 1, 8) || !verify_read(id, 255, 8) ||
        !verify_read(id, 4096, 8) || !verify_read(id, FixtureSectors - 8, 8) ||
        !verify_read(id, FixtureSectors - 1, 1)) return false;
    log("[BLOCK-PROBE] FIRST LAST AND MULTI SECTOR DATA PASS\r\n");
    if (BlockDevice::read(id, FixtureSectors, 1, buffer, sizeof(buffer)) != Result::OutOfRange ||
        BlockDevice::read(id, FixtureSectors - 1, 2, buffer, sizeof(buffer)) != Result::OutOfRange ||
        BlockDevice::read(id, UINT64_MAX, 2, buffer, sizeof(buffer)) != Result::OutOfRange ||
        BlockDevice::read(id, 0, 0, buffer, sizeof(buffer)) != Result::InvalidArgument ||
        BlockDevice::read(id, 0, 1, buffer, SectorBytes - 1) != Result::InvalidArgument ||
        BlockDevice::read(id, 0, 9, buffer, sizeof(buffer)) != Result::InvalidArgument ||
        BlockDevice::read(id, 0, 1, nullptr, sizeof(buffer)) != Result::InvalidArgument) return false;
    log("[BLOCK-PROBE] BOUNDS AND BUFFER VALIDATION PASS\r\n");
    if (BlockDevice::write(id, 0, 1, buffer, sizeof(buffer)) != Result::ReadOnly ||
        BlockDevice::flush(id) != Result::ReadOnly || !verify_read(id, 0, 1)) return false;
    log("[BLOCK-PROBE] READ ONLY POLICY PASS\r\n");
    // More than two complete turns of the current 64-entry split ring.
    for (uint32_t i = 0; i < 160; ++i) {
        const uint64_t lba = (uint64_t(i) * 97u) % (FixtureSectors - 8);
        if (!verify_read(id, lba, 8)) return false;
    }
    log("[BLOCK-PROBE] 160 REPEATED REQUESTS PASS\r\n");
#if defined(__x86_64__) && !defined(YUANXIANGOS_VIRTIO_RESET_FAULT_FIXTURE)
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    if (!VirtioBlk::configure_completion_irq_from_boot() ||
        !VirtioBlk::fixture_suppress_next_completion_irq()) return false;
#endif
    if (!async_read_test(id, info.generation)) {
        log("[STORAGE-WAIT] ASYNC HARDWARE COMPLETION FAILED\r\n");
        return false;
    }
    log("[STORAGE-WAIT] 160 ASYNC READS CANCELLATION AND GENERATION PASS\r\n");
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
    if (!VirtioBlk::fixture_verify_completion_irq()) return false;
#endif
#endif
#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE) && !defined(YUANXIANGOS_VIRTIO_RESET_FAULT_FIXTURE)
    log("[STORAGE-WAIT-FIXTURE] INTERNAL DIAGNOSTIC ONLY\r\n");
    if (!Process::StorageWaitProbe::run(id,info.generation)) return false;
#endif
    if (!lifecycle_test(id)) return false;
#if defined(__x86_64__) && defined(YUANXIANGOS_SERVICE_MANAGER) && defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
    if (!BlockDevice::inspect(id,info)) return false;
    const auto media_before=info.generation;
    const auto baseline=Memory::PhysicalMemory::stats();
    if (!Process::StorageWaitProbe::fault(id,media_before,false)) {
        log("[STORAGE-WAIT-FAULT] CONFIRMED RESET FAILED\r\n");
        return false;
    }
    if (!VirtioBlk::initialize() || !BlockDevice::inspect(id,info) ||
        !info.online || info.generation==media_before || !verify_read(id,0,1)) return false;
    const auto restored=Memory::PhysicalMemory::stats();
    if (restored.allocated_pages!=baseline.allocated_pages || restored.free_pages!=baseline.free_pages) return false;
    log("[STORAGE-WAIT-FAULT] FRESH MEDIA GENERATION AND REBIND PASS\r\n");
    if (!Process::StorageWaitProbe::fault(id,info.generation,true)) {
        log("[STORAGE-WAIT-FAULT] UNCONFIRMED RESET FAILED\r\n");
        return false;
    }
    Platform::DeviceRecord isolated{};
    if (!inspect_binding(isolated) || isolated.state!=Platform::DeviceState::Quarantined ||
        isolated.error!=Platform::DeviceError::ResetUnconfirmed ||
        !isolated.resource_count || Platform::devices().resource_probe_allowed(isolated.pci)) return false;
    log("[STORAGE-WAIT-FAULT] PERMANENT QUARANTINE AND REBIND DENIED PASS\r\n");
#endif
    return true;
}
}

void run() {
    if (!requested()) return;
    log("[BLOCK-PROBE] START READ ONLY DIAGNOSTIC\r\n");
    log(test() ? "[BLOCK-PROBE] PASS\r\n" : "[BLOCK-PROBE] FAIL\r\n");
}
}
