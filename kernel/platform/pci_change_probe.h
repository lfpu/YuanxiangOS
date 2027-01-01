#ifndef YUANXIANGOS_PLATFORM_PCI_CHANGE_PROBE_H
#define YUANXIANGOS_PLATFORM_PCI_CHANGE_PROBE_H

#if defined(YUANXIANGOS_PCI_CHANGE_FIXTURE) && defined(__x86_64__)
#include "pci.h"
#include "device_registry.h"
#include "clock_source.h"
#include "pcie_slot_control.h"
#include "../storage/virtio_blk.h"
#include "../storage/storage_manager.h"
#include "../storage/partition_table.h"
#include "../boot/boot_info.h"
#include "../memory/physical_memory.h"
#include "../port.h"

namespace YuanxiangOS::Platform::PCIChangeProbe {
namespace Detail {
enum class ActiveFault : uint8_t { None, Reset, Missing, Changed, Invalid };
inline ActiveFault active_fault = ActiveFault::None;
inline DeviceRecord active_original_record{};
inline bool active_removal_mode = false;
inline bool active_fault_waiting = false;

inline ActiveFault requested_active_fault() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2)) || !info->cmdline) return ActiveFault::None;
    const char* cursor = reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline));
    constexpr char prefix[] = "yuanxiangos.pcifault=";
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    ActiveFault result = ActiveFault::None;
    while (*cursor) {
        while (space(*cursor)) ++cursor;
        if (!*cursor) break;
        const char* token = cursor;
        unsigned length = 0;
        while (*cursor && !space(*cursor)) { ++cursor; ++length; }
        if (length < sizeof(prefix) - 1) continue;
        unsigned i = 0;
        while (i < sizeof(prefix) - 1 && token[i] == prefix[i]) ++i;
        if (i != sizeof(prefix) - 1) continue;
        if (result != ActiveFault::None) return ActiveFault::Invalid;
        const auto equals = [&](const char* value) {
            unsigned n = i;
            while (*value && n < length && token[n] == *value) { ++n; ++value; }
            return !*value && n == length;
        };
        if (equals("reset")) result = ActiveFault::Reset;
        else if (equals("missing")) result = ActiveFault::Missing;
        else if (equals("changed")) result = ActiveFault::Changed;
        else return ActiveFault::Invalid;
    }
    return result;
}
inline bool active_removal_armed = false;
inline bool active_storage_mode = false;
inline Storage::StorageManager::VolumeId active_volume = Storage::StorageManager::InvalidVolume;
inline Vfs::FileHandle active_file = Vfs::InvalidHandle;
inline Vfs::FileHandle active_empty_file = Vfs::InvalidHandle;
inline Storage::MediaGeneration active_media_generation = Storage::InvalidGeneration;
inline uint32_t active_mount_baseline = 0;
inline uint32_t active_volume_baseline = 0;
inline uint8_t active_file_buffer[1300];
inline bool active_device_stopped = false;
inline bool active_removal_finished = false;
inline DeviceId active_pci_id = InvalidDeviceId;
inline Storage::DeviceId active_block_id = Storage::InvalidDevice;
inline uint32_t active_block_count = 0;
inline uint64_t stopped_allocated_pages = 0;
inline uint64_t stopped_free_pages = 0;
inline uint8_t active_read_buffer[Storage::SectorBytes]{};
inline bool armed = false;
inline bool finished = false;
inline uint64_t last_scan = 0;
inline uint64_t started = 0;
inline bool discovery_wait_reported = false;
inline bool test_port_validated = false;
inline bool slot_power_requested = false;
inline bool insertion_events_cleared = false;
inline bool slot_power_off_requested = false;
inline bool replacement_power_requested = false;
inline uint64_t slot_power_off_started = 0;
inline uint64_t slot_power_started = 0;
inline PCIDevice test_port{};
inline PCIeSlot::Capability test_slot{};
inline uint32_t baseline_count = 0;
inline DeviceId discovered_id = InvalidDeviceId;
inline bool discovery_stable = false;
inline bool removal_observed = false;
inline PCIDevice added_identity{};
inline uint64_t baseline_sequence = 0;
inline uint64_t allocated_pages = 0;
inline uint64_t free_pages = 0;
inline void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}
inline void log_hex(uint32_t value) {
    constexpr char digits[] = "0123456789abcdef";
    char text[11] = {'0', 'x'};
    for (unsigned i = 0; i < 8; ++i)
        text[i + 2] = digits[(value >> (28u - i * 4u)) & 15u];
    log(text);
}

struct ConfigReader8 {
    PCIDevice pci;
    uint8_t operator()(unsigned offset) const { return PCI::read8(pci, uint8_t(offset)); }
};
struct ConfigReader16 {
    PCIDevice pci;
    uint16_t operator()(unsigned offset) const { return PCI::read16(pci, uint8_t(offset)); }
};
struct ConfigReader32 {
    PCIDevice pci;
    uint32_t operator()(unsigned offset) const { return PCI::read32(pci, uint8_t(offset)); }
};

inline void report_root_ports() {
    for (uint32_t i = 0; i < devices().count(); ++i) {
        DeviceRecord record{};
        if (!devices().enumerate(i, record) || record.presence != DevicePresence::Present ||
            record.pci.class_code != 6 || record.pci.subclass != 4) continue;
        const auto& pci = record.pci;
        PCIeSlot::Capability cap{};
        if (!PCIeSlot::discover(ConfigReader8{pci}, ConfigReader16{pci}, ConfigReader32{pci}, cap)) {
            log("[PCI-CHANGE-FIXTURE] BRIDGE CAPABILITY REJECTED bus="); log_hex(pci.bus);
            log(" slot="); log_hex(pci.slot);
            log(" function="); log_hex(pci.function);
            log(" buses="); log_hex(PCI::read32(pci, 0x18));
            log(" header="); log_hex(PCI::read8(pci, 0x0e));
            log(" capability_pointer="); log_hex(PCI::read8(pci, 0x34));
            log("\r\n");
            continue;
        }
        log("[PCI-CHANGE-FIXTURE] ROOT PORT bus="); log_hex(pci.bus);
        log(" slot="); log_hex(pci.slot);
        log(" function="); log_hex(pci.function);
        log(" vendor="); log_hex(pci.vendor);
        log(" device="); log_hex(pci.device);
        log(" buses="); log_hex(PCI::read32(pci, 0x18));
        log(" capability="); log_hex(cap.offset);
        log(" slot_capabilities="); log_hex(cap.slot_capabilities);
        log(" slot_control="); log_hex(PCI::read16(pci, cap.offset + PCIeSlot::SlotControlOffset));
        log(" slot_status="); log_hex(PCI::read16(pci, cap.offset + PCIeSlot::SlotStatusOffset));
        log("\r\n");
    }
}

// Restricted to the dedicated Q35 acceptance topology created by the
// host test. Never compiled into the standard YuanxiangOS kernel.
inline bool validate_test_port() {
    const PCIDevice expected{0, 0x10, 0, 0x1b36, 0x000c, 6, 4};
    const auto id = devices().find(expected);
    if (!id) return true; // Legacy PCI discovery fixture has no such port.
    DeviceRecord record{};
    if (!devices().inspect(id, record) || record.presence != DevicePresence::Present ||
        record.state != DeviceState::Discovered || record.driver != DriverKind::None ||
        record.resource_count) return false;
    if (PCI::read32(0, 0, 0, 0) != 0x29c08086u ||
        PCI::read32(expected, 0) != 0x000c1b36u ||
        (PCI::read32(expected, 0x18) & 0x00ffffffu) != 0x00010100u) return false;
    if (!PCIeSlot::discover(ConfigReader8{expected}, ConfigReader16{expected},
                           ConfigReader32{expected}, test_slot)) return false;
    const uint16_t control = PCI::read16(expected, test_slot.offset + PCIeSlot::SlotControlOffset);
    const uint16_t status = PCI::read16(expected, test_slot.offset + PCIeSlot::SlotStatusOffset);
    if (control == UINT16_MAX || status == UINT16_MAX ||
        !(control & PCIeSlot::PowerControllerOff) || (status & PCIeSlot::PresenceDetectState)) return false;
    // No existing PCI identity may be located behind this dedicated port.
    for (uint32_t i = 0; i < devices().count(); ++i) {
        DeviceRecord candidate{};
        if (!devices().enumerate(i, candidate) || candidate.pci.bus == 1) return false;
    }
    test_port = expected;
    test_port_validated = true;
    log("[PCI-CHANGE-FIXTURE] EMPTY NATIVE TEST SLOT VALIDATED\r\n");
    return true;
}

inline bool service_test_slot_power(uint64_t now) {
    if (!test_port_validated || discovered_id) return true;
    if (PCI::read32(test_port, 0) != 0x000c1b36u ||
        (PCI::read32(test_port, 0x18) & 0x00ffffffu) != 0x00010100u) return false;
    const uint8_t control_offset = test_slot.offset + PCIeSlot::SlotControlOffset;
    const uint8_t status_offset = test_slot.offset + PCIeSlot::SlotStatusOffset;
    const uint16_t control = PCI::read16(test_port, control_offset);
    const uint16_t status = PCI::read16(test_port, status_offset);
    if (control == UINT16_MAX || status == UINT16_MAX) return false;
    if (!slot_power_requested) {
        if (!(status & PCIeSlot::PresenceDetectState)) return true;
        if (!PCIeSlot::power_on_required(control, status)) return false;
        if (devices().count() != baseline_count || devices().pending_events() ||
            devices().event_sequence() != baseline_sequence) return false;
        // The host test owns this initially empty slot and inserts only a
        // disposable, unbound, read-only VirtIO endpoint. Preserve every
        // other Slot Control bit; never assign BARs or enable endpoint DMA.
        const uint16_t requested = PCIeSlot::power_control_value(control, true);
        PCI::write16(test_port, control_offset, requested);
        if (PCI::read16(test_port, control_offset) != requested) return false;
        slot_power_requested = true;
        slot_power_started = now;
        log("[PCI-CHANGE-FIXTURE] NATIVE SLOT POWER ON REQUESTED\r\n");
        return true;
    }
    if (control & PCIeSlot::PowerControllerOff) return false;
    if (!(status & PCIeSlot::PresenceDetectState)) return false;
    if (now - slot_power_started >= 5000u && PCI::read32(1, 0, 0, 0) == UINT32_MAX) return false;
    return true;
}

// Acknowledge insertion-related W1C events before the host is allowed
// to request removal. In particular, insertion itself may set ABP.
inline bool clear_insertion_events() {
    if (!test_port_validated) return true;
    const uint8_t offset = test_slot.offset + PCIeSlot::SlotStatusOffset;
    const uint16_t status = PCI::read16(test_port, offset);
    if (status == UINT16_MAX || !(status & PCIeSlot::PresenceDetectState) ||
        (status & PCIeSlot::PowerFaultDetected)) return false;
    if (!(status & PCIeSlot::CommandCompleted)) return false;
    constexpr uint16_t acknowledged = PCIeSlot::AttentionButtonPressed |
        PCIeSlot::PresenceDetectChanged | PCIeSlot::CommandCompleted |
        PCIeSlot::MrlSensorChanged | PCIeSlot::DataLinkStateChanged;
    PCI::write16(test_port, offset, uint16_t(status & acknowledged));
    const uint16_t after = PCI::read16(test_port, offset);
    if (after == UINT16_MAX || !(after & PCIeSlot::PresenceDetectState) ||
        (after & PCIeSlot::AttentionButtonPressed) ||
        (after & PCIeSlot::CommandCompleted)) return false;
    insertion_events_cleared = true;
    log("[PCI-CHANGE-FIXTURE] INSERTION EVENTS ACKNOWLEDGED; REMOVAL ARMED\r\n");
    return true;
}

inline bool service_test_slot_removal(uint64_t now) {
    if (!test_port_validated || !discovery_stable || !insertion_events_cleared) return true;
    if (PCI::read32(test_port, 0) != 0x000c1b36u ||
        (PCI::read32(test_port, 0x18) & 0x00ffffffu) != 0x00010100u) return false;
    const uint8_t control_offset = test_slot.offset + PCIeSlot::SlotControlOffset;
    const uint8_t status_offset = test_slot.offset + PCIeSlot::SlotStatusOffset;
    const uint16_t control = PCI::read16(test_port, control_offset);
    const uint16_t status = PCI::read16(test_port, status_offset);
    if (control == UINT16_MAX || status == UINT16_MAX ||
        (status & PCIeSlot::PowerFaultDetected)) return false;
    if (removal_observed) {
        // The old identity remains retired even if the same endpoint is
        // inserted again. Power-on permits observation, never rebinding.
        if (replacement_power_requested) return !(control & PCIeSlot::PowerControllerOff);
        if (!(status & PCIeSlot::PresenceDetectState)) return true;
        if (!PCIeSlot::power_on_required(control, status)) return false;
        DeviceRecord retired{};
        if (!devices().inspect(discovered_id, retired) ||
            retired.presence != DevicePresence::Missing || retired.resource_count ||
            retired.driver != DriverKind::None) return false;
        const uint16_t requested = PCIeSlot::power_control_value(control, true);
        PCI::write16(test_port, control_offset, requested);
        if (PCI::read16(test_port, control_offset) != requested) return false;
        replacement_power_requested = true;
        log("[PCI-CHANGE-FIXTURE] RETIRED SLOT REINSERTION POWER ON\r\n");
        return true;
    }
    if (slot_power_off_requested) {
        if (!(control & PCIeSlot::PowerControllerOff)) return false;
        if (now - slot_power_off_started >= 5000u &&
            (status & PCIeSlot::PresenceDetectState)) return false;
        return true;
    }
    if (!PCIeSlot::removal_requested(control, status)) return true;
    DeviceRecord record{};
    if (!devices().inspect(discovered_id, record) || record.presence != DevicePresence::Present ||
        record.state != DeviceState::Discovered || record.driver != DriverKind::None ||
        record.resource_count || record.pci.bus != 1 || record.pci.slot || record.pci.function) return false;
    // Exactly one known endpoint, no subordinate bridge or other device.
    for (uint32_t i = 0; i < devices().count(); ++i) {
        DeviceRecord candidate{};
        if (!devices().enumerate(i, candidate)) return false;
        if (candidate.pci.bus == 1 && candidate.id != discovered_id) return false;
    }
    const uint32_t identity = PCI::read32(added_identity, 0);
    const uint16_t command = PCI::read16(added_identity, 4);
    if (identity != 0x10421af4u || command == UINT16_MAX || (command & 7u)) return false;
    log("[PCI-CHANGE-FIXTURE] NATIVE REMOVAL REQUEST AND UNBOUND ENDPOINT VALIDATED\r\n");
    const uint16_t requested = PCIeSlot::power_control_value(control, false);
    PCI::write16(test_port, control_offset, requested);
    if (PCI::read16(test_port, control_offset) != requested) return false;
    slot_power_off_requested = true;
    slot_power_off_started = now;
    log("[PCI-CHANGE-FIXTURE] NATIVE SLOT POWER OFF REQUESTED\r\n");
    return true;
}

inline bool storage_removal_requested() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2)) || !info->cmdline) return false;
    const char* cursor = reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline));
    constexpr char option[] = "yuanxiangos.storage_removal=1";
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    unsigned matches = 0;
    while (*cursor) {
        while (space(*cursor)) ++cursor;
        if (!*cursor) break;
        const char* begin = cursor;
        unsigned length = 0;
        while (*cursor && !space(*cursor)) { ++cursor; ++length; }
        if (length != sizeof(option) - 1) continue;
        unsigned i = 0;
        while (i < length && begin[i] == option[i]) ++i;
        if (i == length) ++matches;
    }
    return matches == 1;
}

inline bool cleanup_active_storage() {
    namespace M = Storage::StorageManager;
    bool passed = true;
    if (active_file) {
        if (Vfs::close(active_file) == Vfs::Result::Ok) active_file = Vfs::InvalidHandle;
        else passed = false;
    }
    if (active_empty_file) {
        if (Vfs::close(active_empty_file) == Vfs::Result::Ok) active_empty_file = Vfs::InvalidHandle;
        else passed = false;
    }
    if (active_volume) {
        if (M::unmount(active_volume) == Vfs::Result::Ok) active_volume = M::InvalidVolume;
        else passed = false;
    }
    return passed && M::count() == active_volume_baseline && Vfs::mount_count() == active_mount_baseline;
}

inline bool prepare_active_storage() {
    namespace M = Storage::StorageManager;
    namespace P = Storage::PartitionTable;
    using R = Vfs::Result;
    static P::Table snapshot{};
    Storage::Result io = Storage::Result::Ok;
    if (P::scan(active_block_id, snapshot, io) != P::ScanResult::Ok ||
        io != Storage::Result::Ok || snapshot.count != 1 ||
        snapshot.entries[0].index != 1 || snapshot.entries[0].first_lba != 2048 ||
        snapshot.entries[0].sector_count != 70000) return false;
    active_mount_baseline = Vfs::mount_count();
    active_volume_baseline = M::count();
    active_media_generation = snapshot.generation;
    // Use a temporary mount only in the isolated PCI fixture. Runtime must
    // not dispatch another userspace quantum until this diagnostic is done.
    if (M::mount_fat32(active_block_id, 1, "/Documents", active_volume) != R::Ok) return false;
    bool passed = Vfs::open("/Documents/DATA/PAYLOAD.BIN", active_file) == R::Ok &&
                  Vfs::open("/Documents/EMPTY.TXT", active_empty_file) == R::Ok;
    uint32_t transferred = 0;
    if (passed) passed = Vfs::read(active_file, active_file_buffer, sizeof(active_file_buffer), transferred) == R::Ok &&
                         transferred == sizeof(active_file_buffer);
    if (passed) {
        for (uint32_t i = 0; i < sizeof(active_file_buffer); ++i)
            if (active_file_buffer[i] != uint8_t(i * 29u + (i >> 8u) * 17u + 0x53u)) passed = false;
    }
    M::VolumeInfo mounted{};
    passed = passed && M::inspect(active_volume, mounted) && mounted.state == M::State::Mounted &&
             mounted.generation == active_media_generation && mounted.open_files == 2 &&
             M::unmount(active_volume) == R::Busy;
    if (!passed) {
        if (!cleanup_active_storage()) for (;;) asm volatile("cli; hlt");
        return false;
    }
    log("[PCI-CHANGE-FIXTURE] ACTIVE STORAGE MOUNT AND OPEN FILES PASS\r\n");
    return true;
}

inline bool verify_failed_storage() {
    if (!active_storage_mode) return true;
    namespace M = Storage::StorageManager;
    using R = Vfs::Result;
    M::refresh();
    M::VolumeInfo info{};
    if (!M::inspect(active_volume, info) || info.state != M::State::Failed ||
        info.generation != active_media_generation || info.open_files != 2) return false;
    for (auto& byte : active_file_buffer) byte = 0xcc;
    uint32_t transferred = 0;
    Vfs::NodeInfo node{};
    bool present = false;
    Vfs::FileHandle rejected = Vfs::InvalidHandle;
    if (Vfs::read(active_file, active_file_buffer, 1, transferred) != R::DeviceFailed || transferred ||
        Vfs::read_at(active_file, 0, active_file_buffer, 0, transferred) != R::DeviceFailed || transferred ||
        Vfs::read(active_empty_file, active_file_buffer, 1, transferred) != R::DeviceFailed || transferred ||
        Vfs::seek(active_file, 0) != R::DeviceFailed ||
        Vfs::stat("/Documents", node) != R::DeviceFailed ||
        Vfs::list("/Documents", 0, node, present) != R::DeviceFailed || present ||
        Vfs::open("/Documents/DATA/PAYLOAD.BIN", rejected) != R::DeviceFailed || rejected ||
        M::unmount(active_volume) != R::Busy) return false;
    for (auto byte : active_file_buffer) if (byte != 0xcc) return false;
    return true;
}

inline bool complete_active_storage() {
    if (!active_storage_mode) return true;
    namespace M = Storage::StorageManager;
    if (!verify_failed_storage()) return false;
    const auto retired_volume = active_volume;
    const auto retired_file = active_file;
    if (!cleanup_active_storage()) return false;
    M::VolumeInfo old{};
    Vfs::NodeInfo original{};
    uint32_t transferred = 0;
    if (M::inspect(retired_volume, old) || M::unmount(retired_volume) != Vfs::Result::InvalidHandle ||
        Vfs::read(retired_file, active_file_buffer, 1, transferred) != Vfs::Result::InvalidHandle ||
        Vfs::stat("/Documents/LICENSE.TXT", original) != Vfs::Result::Ok || original.directory) return false;
    M::VolumeId rejected = M::InvalidVolume;
    if (M::mount_fat32(active_block_id, 1, "/Documents", rejected) != Vfs::Result::DeviceFailed || rejected) return false;
    log("[PCI-CHANGE-FIXTURE] REMOVED STORAGE HANDLES AND MOUNT RECLAIMED PASS\r\n");
    return true;
}

// Separate acceptance path for a boot-configured, active block endpoint.
// This deliberately does not allocate BARs or bind a hot-added device.
inline bool prepare_active_removal() {
    const PCIDevice port{0, 0x10, 0, 0x1b36, 0x000c, 6, 4};
    const PCIDevice endpoint{1, 0, 0, 0x1af4, 0x1042, 1, 0};
    if (PCI::read32(0, 0, 0, 0) != 0x29c08086u ||
        PCI::read32(port, 0) != 0x000c1b36u ||
        (PCI::read32(port, 0x18) & 0x00ffffffu) != 0x00010100u) return false;
    DeviceRecord bridge{}, record{};
    if (!devices().inspect(devices().find(port), bridge) ||
        bridge.presence != DevicePresence::Present || bridge.state != DeviceState::Discovered ||
        bridge.driver != DriverKind::None || bridge.resource_count) return false;
    active_pci_id = devices().find(endpoint);
    if (!devices().inspect(active_pci_id, record) || record.presence != DevicePresence::Present ||
        record.state != DeviceState::Active || record.driver != DriverKind::VirtioBlk ||
        !record.resource_count) return false;
    for (uint32_t i = 0; i < devices().count(); ++i) {
        DeviceRecord candidate{};
        if (!devices().enumerate(i, candidate)) return false;
        if (candidate.pci.bus == 1 && candidate.id != active_pci_id) return false;
        if (candidate.pci.vendor == 0x1af4 && candidate.pci.device == 0x1042 &&
            candidate.id != active_pci_id) return false;
    }
    if (!PCIeSlot::discover(ConfigReader8{port}, ConfigReader16{port}, ConfigReader32{port}, test_slot)) return false;
    test_port = port;
    added_identity = endpoint;
    const uint16_t control = PCI::read16(port, test_slot.offset + PCIeSlot::SlotControlOffset);
    const uint16_t status = PCI::read16(port, test_slot.offset + PCIeSlot::SlotStatusOffset);
    const uint16_t command = PCI::read16(endpoint, 4);
    if (control == UINT16_MAX || status == UINT16_MAX || command == UINT16_MAX ||
        (control & PCIeSlot::PowerControllerOff) || !(status & PCIeSlot::PresenceDetectState) ||
        (status & PCIeSlot::PowerFaultDetected) || (command & 6u) != 6u) return false;
    active_block_id = Storage::VirtioBlk::device_id();
    active_block_count = Storage::BlockDevice::count();
    active_storage_mode = storage_removal_requested();
    Storage::DeviceInfo info{};
    if (!Storage::VirtioBlk::ready() || active_block_count != 1 ||
        !Storage::BlockDevice::inspect(active_block_id, info) || !info.online ||
        !info.geometry.read_only || info.geometry.sector_count != (active_storage_mode ? 72064u : 8192u) ||
        Storage::BlockDevice::read(active_block_id, 0, 1, active_read_buffer,
                                   sizeof(active_read_buffer)) != Storage::Result::Ok) return false;
    if (!active_storage_mode) {
        for (uint32_t i = 0; i < sizeof(active_read_buffer); ++i)
            if (active_read_buffer[i] != uint8_t(i * 29u + (i >> 8u) * 7u + 0x5au)) return false;
    } else if (active_read_buffer[510] != 0x55 || active_read_buffer[511] != 0xaa) return false;
    // Clear stale boot events, not the live Presence Detect State bit.
    constexpr uint16_t events = PCIeSlot::AttentionButtonPressed | PCIeSlot::PresenceDetectChanged |
        PCIeSlot::CommandCompleted | PCIeSlot::MrlSensorChanged | PCIeSlot::DataLinkStateChanged;
    PCI::write16(port, test_slot.offset + PCIeSlot::SlotStatusOffset, uint16_t(status & events));
    const uint16_t after = PCI::read16(port, test_slot.offset + PCIeSlot::SlotStatusOffset);
    if (after == UINT16_MAX || (after & events) || !(after & PCIeSlot::PresenceDetectState) ||
        (after & PCIeSlot::PowerFaultDetected) || devices().pending_events() || devices().events_overflowed()) return false;
    baseline_count = devices().count();
    baseline_sequence = devices().event_sequence();
    const auto memory = Memory::PhysicalMemory::stats();
    allocated_pages = memory.allocated_pages;
    free_pages = memory.free_pages;
    active_original_record = record;
    active_fault = requested_active_fault();
    if (active_fault == ActiveFault::Invalid) return false;
    if (active_storage_mode && (active_fault != ActiveFault::None || !prepare_active_storage())) return false;
    active_removal_armed = true;
    log("[PCI-CHANGE-FIXTURE] ACTIVE BLOCK DATA AND TOPOLOGY PASS\r\n");
    log("[PCI-CHANGE-FIXTURE] ACTIVE REMOVAL ARMED\r\n");
    return true;
}

inline bool active_block_offline() {
    Storage::DeviceInfo info{};
    if (Storage::VirtioBlk::ready() || Storage::VirtioBlk::device_id() != active_block_id ||
        Storage::BlockDevice::count() != active_block_count ||
        !Storage::BlockDevice::inspect(active_block_id, info) || info.online) return false;
    for (auto& byte : active_read_buffer) byte = 0xcc;
    if (Storage::BlockDevice::read(active_block_id, 0, 1, active_read_buffer,
                                   sizeof(active_read_buffer)) != Storage::Result::DeviceFailed) return false;
    for (auto byte : active_read_buffer) if (byte != 0xcc) return false;
    return true;
}

inline bool verify_active_quarantine(DevicePresence presence) {
    DeviceRecord record{};
    if (!devices().inspect(active_pci_id, record) || record.presence != presence ||
        record.state != DeviceState::Quarantined || record.driver != DriverKind::VirtioBlk ||
        record.error != DeviceError::ResetUnconfirmed ||
        record.resource_count != active_original_record.resource_count ||
        devices().count() != baseline_count || devices().events_overflowed()) return false;
    for (uint32_t i = 0; i < record.resource_count; ++i) {
        const auto& a = record.resources[i];
        const auto& b = active_original_record.resources[i];
        if (a.base != b.base || a.length != b.length || a.bar != b.bar || a.address64 != b.address64 || a.prefetchable != b.prefetchable) return false;
    }
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        if (!active_block_offline() || Storage::VirtioBlk::initialize() || Storage::VirtioBlk::stop() ||
            devices().begin_probe(active_pci_id, DriverKind::VirtioBlk) ||
            devices().resource_probe_allowed(added_identity)) return false;
    }
    const auto memory = Memory::PhysicalMemory::stats();
    if (memory.allocated_pages != allocated_pages || memory.free_pages != free_pages) return false;
    const uint16_t command = PCI::read16(added_identity, 4);
    const uint16_t control = PCI::read16(test_port, test_slot.offset + PCIeSlot::SlotControlOffset);
    const uint16_t status = PCI::read16(test_port, test_slot.offset + PCIeSlot::SlotStatusOffset);
    return PCI::read32(added_identity, 0) == 0x10421af4u && command != UINT16_MAX && !(command & 4u) &&
           control != UINT16_MAX && !(control & PCIeSlot::PowerControllerOff) &&
           status != UINT16_MAX && (status & PCIeSlot::PresenceDetectState) &&
           !(status & PCIeSlot::PowerFaultDetected);
}

inline bool run_active_fault() {
    if (active_fault == ActiveFault::Reset) {
        if (!Storage::VirtioBlk::fixture_withhold_next_stop_confirmation() || Storage::VirtioBlk::stop() ||
            !verify_active_quarantine(DevicePresence::Present) || devices().pending_events() ||
            devices().event_sequence() != baseline_sequence) return false;
        log("[PCI-CHANGE-FIXTURE] RESET UNCONFIRMED DMA RETAINED POWER OFF DENIED PASS\r\n");
    } else if (active_fault == ActiveFault::Missing || active_fault == ActiveFault::Changed) {
        const bool changed = active_fault == ActiveFault::Changed;
        if (!Storage::VirtioBlk::fixture_inject_identity_loss(changed)) return false;
        // Let the ordinary runtime maintenance path perform isolation.
        // Never call service_presence() directly from this fault branch.
        active_fault_waiting = true;
        return true;
    } else return false;
    active_removal_finished = true;
    return true;
}

inline bool verify_runtime_identity_fault() {
        const bool changed = active_fault == ActiveFault::Changed;
        const auto presence = changed ? DevicePresence::IdentityChanged : DevicePresence::Missing;
        DeviceRecord current{};
        if (!devices().inspect(active_pci_id, current) || current.presence != presence) return false;
        if (current.state == DeviceState::Active) return true;
        if (!verify_active_quarantine(presence)) return false;
        DeviceEvent event{};
        const auto kind = changed ? DeviceEventKind::IdentityChanged : DeviceEventKind::Missing;
        if (!devices().next_event(event) || event.kind != kind || event.device_id != active_pci_id ||
            event.sequence != baseline_sequence + 1 || devices().pending_events()) return false;
        PCI::InventoryReport report{};
        if (PCI::rescan_inventory(report) || report.discovered || report.rejected != 1 ||
            report.missing != (changed ? 0u : 1u) || report.identity_changed != (changed ? 1u : 0u) ||
            devices().pending_events() || devices().event_sequence() != baseline_sequence + 1 ||
            !verify_active_quarantine(presence)) return false;
        log(changed ? "[PCI-CHANGE-FIXTURE] CHANGED IDENTITY DMA RETAINED REBIND DENIED PASS\r\n" :
                      "[PCI-CHANGE-FIXTURE] MISSING IDENTITY DMA RETAINED REBIND DENIED PASS\r\n");
    active_fault_waiting = false;
    active_removal_finished = true;
    log("[PCI-CHANGE-FIXTURE] RUNTIME PRESENCE MAINTENANCE ISOLATION PASS\r\n");
    return true;
}

inline bool poll_active_removal(uint64_t now) {
    if (active_fault_waiting) return verify_runtime_identity_fault();
    if (active_removal_finished) return true;
    if (PCI::read32(test_port, 0) != 0x000c1b36u ||
        (PCI::read32(test_port, 0x18) & 0x00ffffffu) != 0x00010100u) return false;
    const uint8_t control_offset = test_slot.offset + PCIeSlot::SlotControlOffset;
    const uint16_t control = PCI::read16(test_port, control_offset);
    const uint16_t status = PCI::read16(test_port, test_slot.offset + PCIeSlot::SlotStatusOffset);
    if (control == UINT16_MAX || status == UINT16_MAX || (status & PCIeSlot::PowerFaultDetected)) return false;
    DeviceRecord record{};
    if (!devices().inspect(active_pci_id, record) || devices().count() != baseline_count ||
        devices().events_overflowed()) return false;
    if (!active_device_stopped) {
        if (record.presence != DevicePresence::Present || record.state != DeviceState::Active ||
            record.driver != DriverKind::VirtioBlk || !Storage::VirtioBlk::ready() ||
            PCI::read32(added_identity, 0) != 0x10421af4u || devices().pending_events() ||
            devices().event_sequence() != baseline_sequence) return false;
        if (!PCIeSlot::removal_requested(control, status)) return true;
        log("[PCI-CHANGE-FIXTURE] ACTIVE REMOVAL REQUEST VALIDATED\r\n");
        if (active_fault != ActiveFault::None) return run_active_fault();
        // stop() rejects busy requests, detaches the block backend, confirms
        // hardware reset, disables bus mastering, and releases DMA.
        // No slot power write is permitted when any stop gate fails.
        if (!Storage::VirtioBlk::stop() || !active_block_offline() || !verify_failed_storage()) return false;
        if (active_storage_mode) log("[PCI-CHANGE-FIXTURE] STOPPED STORAGE REFERENCES ISOLATED PASS\r\n");
        const uint16_t command = PCI::read16(added_identity, 4);
        if (PCI::read32(added_identity, 0) != 0x10421af4u || command == UINT16_MAX || (command & 4u) ||
            !devices().inspect(active_pci_id, record) || record.state != DeviceState::Stopped ||
            record.presence != DevicePresence::Present || record.error != DeviceError::None) return false;
        const auto memory = Memory::PhysicalMemory::stats();
        if (memory.allocated_pages >= allocated_pages || memory.free_pages <= free_pages ||
            allocated_pages - memory.allocated_pages != memory.free_pages - free_pages) return false;
        stopped_allocated_pages = memory.allocated_pages;
        stopped_free_pages = memory.free_pages;
        log("[PCI-CHANGE-FIXTURE] ACTIVE BLOCK OFFLINE RESET AND DMA RELEASE PASS\r\n");
        const uint16_t current_control = PCI::read16(test_port, control_offset);
        const uint16_t current_status = PCI::read16(test_port, test_slot.offset + PCIeSlot::SlotStatusOffset);
        if (!PCIeSlot::removal_requested(current_control, current_status)) return false;
        const uint16_t requested = PCIeSlot::power_control_value(current_control, false);
        PCI::write16(test_port, control_offset, requested);
        if (PCI::read16(test_port, control_offset) != requested) return false;
        active_device_stopped = true;
        slot_power_off_started = now;
        log("[PCI-CHANGE-FIXTURE] ACTIVE SLOT POWER OFF REQUESTED\r\n");
        return true;
    }
    if (!(control & PCIeSlot::PowerControllerOff)) return false;
    if (status & PCIeSlot::PresenceDetectState) return now - slot_power_off_started < 5000u;
    const uint32_t identity = PCI::read32(added_identity, 0);
    if (uint16_t(identity) != 0xffffu && uint16_t(identity) != 0u) return now - slot_power_off_started < 5000u;
    PCI::InventoryReport report{};
    if (PCI::rescan_inventory(report) || report.missing != 1 || report.discovered ||
        report.identity_changed || report.rejected || !devices().inspect(active_pci_id, record) ||
        record.state != DeviceState::Stopped || record.presence != DevicePresence::Missing) return false;
    DeviceEvent event{};
    if (!devices().next_event(event) || event.kind != DeviceEventKind::Missing ||
        event.device_id != active_pci_id || event.sequence != baseline_sequence + 1 ||
        devices().pending_events()) return false;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        if (Storage::VirtioBlk::initialize() || !active_block_offline() ||
            devices().begin_probe(active_pci_id, DriverKind::VirtioBlk) ||
            devices().resource_probe_allowed(added_identity)) return false;
    }
    PCI::InventoryReport repeated{};
    if (PCI::rescan_inventory(repeated) || repeated.missing != 1 || repeated.discovered ||
        devices().pending_events() || devices().event_sequence() != baseline_sequence + 1) return false;
    const auto memory = Memory::PhysicalMemory::stats();
    if (memory.allocated_pages != stopped_allocated_pages || memory.free_pages != stopped_free_pages) return false;
    if (!complete_active_storage()) return false;
    active_removal_finished = true;
    log("[PCI-CHANGE-FIXTURE] ACTIVE DEVICE REMOVED OFFLINE ID RETAINED PASS\r\n");
    return true;
}

inline void fail() {
    if (active_storage_mode && active_volume && !cleanup_active_storage()) {
        log("[PCI-CHANGE-FIXTURE] UNSAFE STORAGE MOUNT RETAINED; HALTING\r\n");
        for (;;) asm volatile("cli; hlt");
    }
    finished = true;
    log("[PCI-CHANGE-FIXTURE] FAIL\r\n");
}
}

inline bool blocks_user_dispatch() {
    return Detail::active_storage_mode && Detail::active_volume != Storage::StorageManager::InvalidVolume;
}

inline void poll() {
    using namespace Detail;
    if (finished) return;
    const uint64_t now = ClockSource::milliseconds();
    // Select the boot-populated test topology only once. A normal empty
    // slot remains entirely on the existing discovery acceptance path.
    if (!armed && !active_removal_armed) {
        const PCIDevice endpoint{1, 0, 0, 0x1af4, 0x1042, 1, 0};
        DeviceRecord candidate{};
        if (devices().inspect(devices().find(endpoint), candidate) &&
            candidate.state == DeviceState::Active && candidate.driver == DriverKind::VirtioBlk) {
            active_removal_mode = true;
            started = last_scan = now;
            if (!prepare_active_removal()) fail();
            return;
        }
    }
    if (active_removal_mode) {
        if (active_removal_finished) return;
        if (now - started >= 60000u) { fail(); return; }
        if (now - last_scan < 1000u) return;
        last_scan = now;
        if (!poll_active_removal(now)) fail();
        return;
    }
    if (!armed) {
        if (!Storage::VirtioBlk::ready() || devices().pending_events() || devices().events_overflowed()) {
            fail();
            return;
        }
        baseline_count = devices().count();
        baseline_sequence = devices().event_sequence();
        const auto baseline = Memory::PhysicalMemory::stats();
        allocated_pages = baseline.allocated_pages;
        free_pages = baseline.free_pages;
        started = last_scan = now;
        if (!validate_test_port()) { fail(); return; }
        armed = true;
        report_root_ports();
        log("[PCI-CHANGE-FIXTURE] ARMED\r\n");
        return;
    }
    if (now - started >= 60000u) { fail(); return; }
    if (now - last_scan < 1000u) return;
    last_scan = now;
    if (!service_test_slot_power(now) || !service_test_slot_removal(now)) { fail(); return; }
    PCI::InventoryReport report{};
    const bool complete = PCI::rescan_inventory(report);
    Storage::VirtioBlk::service_presence();
    if ((!discovery_stable && (!complete || report.missing || report.identity_changed || report.rejected)) ||
        devices().events_overflowed() || !Storage::VirtioBlk::ready()) {
        fail();
        return;
    }
    DeviceEvent event{};
    if (!discovered_id && !report.discovered) {
        if (!discovery_wait_reported && now - started >= 5000u) {
            discovery_wait_reported = true;
            log("[PCI-CHANGE-FIXTURE] WAITING FOR VISIBLE DEVICE\r\n");
            report_root_ports();
        }
        if (devices().count() != baseline_count || devices().pending_events() ||
            devices().event_sequence() != baseline_sequence) fail();
        return;
    }
    if (!discovered_id) {
        if (report.discovered != 1 || devices().count() != baseline_count + 1 ||
            !devices().next_event(event) || event.kind != DeviceEventKind::Discovered ||
            event.device_id != baseline_count + 1 || event.sequence != baseline_sequence + 1 ||
            devices().pending_events()) { fail(); return; }
        DeviceRecord record{};
        if (!devices().inspect(event.device_id, record) || record.state != DeviceState::Discovered ||
            record.driver != DriverKind::None || record.resource_count || record.presence != DevicePresence::Present ||
            record.pci.vendor != 0x1af4 || record.pci.class_code != 0x01 ||
            devices().resource_probe_allowed(record.pci)) { fail(); return; }
        if (test_port_validated) {
            const uint16_t command = PCI::read16(record.pci, 4);
            if (!slot_power_requested || record.pci.bus != 1 || record.pci.slot != 0 ||
                record.pci.function != 0 || record.pci.device != 0x1042 ||
                command == UINT16_MAX || (command & 7u)) { fail(); return; }
            log("[PCI-CHANGE-FIXTURE] NATIVE SLOT POWER AND CONFIG ACCESS PASS\r\n");
        }
        discovered_id = event.device_id;
        added_identity = record.pci;
        log("[PCI-CHANGE-FIXTURE] ADDED DEVICE bus="); log_hex(added_identity.bus);
        log(" slot="); log_hex(added_identity.slot);
        log(" function="); log_hex(added_identity.function);
        log(" command="); log_hex(PCI::read16(added_identity, 4));
        log("\r\n");
        report_root_ports();
        log("[PCI-CHANGE-FIXTURE] DEVICE DISCOVERY PASS\r\n");
        return;
    }
    const auto after = Memory::PhysicalMemory::stats();
    if (report.discovered || devices().count() != baseline_count + 1 ||
        after.allocated_pages != allocated_pages || after.free_pages != free_pages) { fail(); return; }
    if (!discovery_stable) {
        if (devices().pending_events() || devices().event_sequence() != baseline_sequence + 1) { fail(); return; }
        if (!clear_insertion_events()) { fail(); return; }
        discovery_stable = true;
        log("[PCI-CHANGE-FIXTURE] STABLE ID NO DUPLICATE EVENT PASS\r\n");
        return;
    }
    DeviceRecord record{};
    if (!devices().inspect(discovered_id, record) || record.state != DeviceState::Discovered ||
        record.driver != DriverKind::None || record.resource_count || report.identity_changed) { fail(); return; }
    const uint32_t hardware_id = PCI::read32(added_identity, 0);
    const bool absent = !uint16_t(hardware_id) || uint16_t(hardware_id) == 0xffffu;
    if (!removal_observed) {
        if (!absent) {
            if (!complete || record.presence != DevicePresence::Present || devices().pending_events() ||
                devices().event_sequence() != baseline_sequence + 1) fail();
            return;
        }
        if (complete || report.missing != 1 || report.rejected || record.presence != DevicePresence::Missing ||
            !devices().next_event(event) || event.device_id != discovered_id || event.kind != DeviceEventKind::Missing ||
            event.sequence != baseline_sequence + 2 || devices().pending_events() ||
            devices().begin_probe(discovered_id, DriverKind::VirtioBlk) ||
            devices().resource_probe_allowed(added_identity)) { fail(); return; }
        if (test_port_validated) {
            const uint16_t status = PCI::read16(test_port, test_slot.offset + PCIeSlot::SlotStatusOffset);
            if (!slot_power_off_requested || status == UINT16_MAX ||
                (status & PCIeSlot::PresenceDetectState)) { fail(); return; }
        }
        removal_observed = true;
        log("[PCI-CHANGE-FIXTURE] ACTUAL DEVICE REMOVAL OBSERVED PASS\r\n");
        return;
    }
    if (record.presence != DevicePresence::Missing || report.missing != 1 ||
        devices().pending_events() || devices().event_sequence() != baseline_sequence + 2 ||
        devices().begin_probe(discovered_id, DriverKind::VirtioBlk)) { fail(); return; }
    // Wait for the host to add an identical device at the retired BDF.
    if (absent) return;
    const uint32_t expected_id = uint32_t(added_identity.vendor) | (uint32_t(added_identity.device) << 16);
    if (hardware_id != expected_id || report.rejected != 1 || complete ||
        devices().find(added_identity) != discovered_id || devices().resource_probe_allowed(added_identity)) { fail(); return; }
    finished = true;
    log("[PCI-CHANGE-FIXTURE] RETIRED BDF REUSE REJECTED PASS\r\n");
}
}
#endif
#endif
