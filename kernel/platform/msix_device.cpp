#include "msix_device.h"
#include "apic_irq.h"
#include "dma.h"
#include "../memory/device_mmio.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Platform::Msi {
namespace {
const DeviceResource* find_resource(const DeviceRecord& record, uint8_t bar) {
    for (uint32_t i = 0; i < record.resource_count; ++i)
        if (record.resources[i].bar == bar) return &record.resources[i];
    return nullptr;
}

uintptr_t map_resource(const DeviceResource& resource) {
    if (!resource.base || !resource.length || resource.length > UINT64_MAX - resource.base) return 0;
    constexpr uint64_t limit = 0x100000000ULL;
    if (resource.base < limit) {
        if (!Memory::validate_device_mmio(resource.base, resource.length)) return 0;
        return static_cast<uintptr_t>(resource.base);
    }
    const uintptr_t address = Memory::VirtualMemory::map_device_mmio(resource.base, resource.length);
    if (!address || resource.length > UINTPTR_MAX - address) return 0;
    const auto root = Memory::VirtualMemory::kernel_directory();
    for (uint64_t offset = 0; offset < resource.length; offset += Memory::PageSize) {
        const uintptr_t page = address + static_cast<uintptr_t>(offset);
        const auto mapping = Memory::VirtualMemory::translate(root, page);
        if (!mapping.present || !mapping.writable || mapping.user ||
            mapping.physical != resource.base + offset || !Memory::VirtualMemory::mmio_mapping(page)) return 0;
    }
    return address;
}
}

bool MsixDevice::identity_present() const {
    DeviceRecord record{};
    if (!owner_ || !devices().inspect(owner_, record) || record.presence != DevicePresence::Present ||
        record.state != DeviceState::Active || record.driver == DriverKind::None) return false;
    const uint32_t identity = PCI::read32(device_, 0);
    const uint32_t type = PCI::read32(device_, 8);
    return uint16_t(identity) == device_.vendor && uint16_t(identity >> 16) == device_.device &&
           uint8_t(type >> 24) == device_.class_code && uint8_t(type >> 16) == device_.subclass;
}

bool MsixDevice::resolve_resources(const DeviceRecord& record) {
    const auto* table = find_resource(record, capability_.table_bar);
    const auto* pending = find_resource(record, capability_.pending_bar);
    if (!table || !pending || !valid_msix_ranges(capability_, table->length, pending->length)) return false;
    uint64_t entry_offset = 0, pending_offset = 0, bit = 0;
    if (!table_entry_offset(capability_, index_, table->length, entry_offset) ||
        !pending_location(capability_, index_, pending->length, pending_offset, bit)) return false;
    const uintptr_t table_base = map_resource(*table);
    const uintptr_t pending_base = table == pending ? table_base : map_resource(*pending);
    if (!table_base || !pending_base) return false;
    table_ = reinterpret_cast<volatile MsixTableEntry*>(table_base + capability_.table_offset);
    pending_ = reinterpret_cast<volatile uint32_t*>(pending_base + pending_offset + ((index_ % 64u) >= 32u ? 4u : 0u));
    pending_bit_ = 1u << (index_ % 32u);
    return true;
}

bool MsixDevice::set_function_control(bool enabled, bool masked) {
    if (!identity_present() || !capability_.offset) return false;
    const uint8_t offset = capability_.offset + 2u;
    const uint16_t before = PCI::read16(device_, offset);
    if (before == UINT16_MAX || (before & 0x7ffu) != capability_.table_size - 1u) return false;
    const uint16_t requested = function_control(before, enabled, masked);
    PCI::write16(device_, offset, requested);
    return PCI::read16(device_, offset) == requested;
}

bool MsixDevice::mask_all_entries() {
    if (!identity_present() || !table_) return false;
    for (uint16_t i = 0; i < capability_.table_size; ++i) {
        table_[i].vector_control = MsixVectorMask;
        DmaBuffer::barrier();
        if (!(table_[i].vector_control & MsixVectorMask)) return false;
    }
    return true;
}

bool MsixDevice::set_entry_mask(bool masked) {
    if (!identity_present() || !table_ || index_ >= capability_.table_size) return false;
    table_[index_].vector_control = masked ? MsixVectorMask : 0u;
    DmaBuffer::barrier();
    return bool(table_[index_].vector_control & MsixVectorMask) == masked;
}

bool MsixDevice::pending_clear() const {
    if (!identity_present() || !pending_) return false;
    DmaBuffer::barrier();
    return !(*pending_ & pending_bit_);
}

bool MsixDevice::quarantine() {
    if (vector_) MsiIrq::retire(vector_, owner_, false);
    quarantined_ = true;
    enabled_ = false;
    prepared_ = false;
    return false;
}

bool MsixDevice::fail_preparation() {
    if (!identity_present()) return quarantine();
    if (!set_function_control(false, true)) return quarantine();
    // Disabling MSI-X alone does not prove that the selected entry
    // has no pending message. Preserve conservative retirement semantics.
    const bool quiet = pending_clear() && ApicIrq::message_vector_idle(vector_);
    if (vector_ && !MsiIrq::retire(vector_, owner_, quiet)) return quarantine();
    vector_ = InvalidVector;
    prepared_ = enabled_ = false;
    return false;
}

}

namespace YuanxiangOS::Platform::Msi {

bool MsixDevice::prepare(DeviceId owner, uint16_t index, DeviceIrqHandler handler, void* context) {
    if (prepared_ || enabled_ || quarantined_ || vector_ || !handler || !ApicIrq::active()) return false;
    DeviceRecord record{};
    if (!devices().inspect(owner, record) || record.state != DeviceState::Active ||
        record.presence != DevicePresence::Present || record.driver == DriverKind::None) return false;
    owner_ = owner;
    device_ = record.pci;
    index_ = index;
    if (!identity_present()) return false;
    Capabilities caps{};
    const auto read8 = [&](unsigned offset) { return PCI::read8(device_, uint8_t(offset)); };
    const auto read16 = [&](unsigned offset) { return PCI::read16(device_, uint8_t(offset)); };
    const auto read32 = [&](unsigned offset) { return PCI::read32(device_, uint8_t(offset)); };
    if (!discover(read8, read16, read32, caps) || !caps.msix.offset ||
        index >= caps.msix.table_size || (caps.msix.control & MsixEnable) ||
        (caps.msi.offset && (caps.msi.control & 1u))) return false;
    const uint16_t command = PCI::read16(device_, 4);
    // Require memory decoding and bus mastering enabled, with INTx disabled.
    if (command == UINT16_MAX || (command & 0x406u) != 0x406u) return false;
    capability_ = caps.msix;
    if (!resolve_resources(record)) return false;
    uint32_t destination = 0;
    if (!ApicIrq::message_destination(destination)) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = [&]() {
        vector_ = MsiIrq::reserve(owner_);
        if (!vector_) return false;
        Message message{};
        if (!encode_message(destination, vector_, message) ||
            !set_function_control(false, true) || !mask_all_entries()) return fail_preparation();
        auto& entry = table_[index_];
        entry.address_low = message.address_low;
        entry.address_high = message.address_high;
        entry.data = message.data;
        DmaBuffer::barrier();
        if (entry.address_low != message.address_low || entry.address_high != message.address_high ||
            entry.data != message.data || !(entry.vector_control & MsixVectorMask)) return fail_preparation();
        if (!pending_clear() || !MsiIrq::activate(vector_, owner_, handler, context)) return fail_preparation();
        // Enable MSI-X in PCI configuration space while retaining the
        // function-wide mask, allowing device-specific vector assignment.
        if (!set_function_control(true, true)) return fail_preparation();
        prepared_ = true;
        return true;
    }();
    X86::restore_interrupts(flags);
    return ok;
}

bool MsixDevice::enable() {
    if (!prepared_ || enabled_ || quarantined_) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = [&]() {
        if (!identity_present() || !set_function_control(true, true) ||
            !set_entry_mask(false)) return fail_preparation();
        // Publish software state before releasing the function-wide mask.
        enabled_ = true;
        if (!set_function_control(true, false)) return fail_preparation();
        return true;
    }();
    X86::restore_interrupts(flags);
    return ok;
}

bool MsixDevice::mask_delivery() {
    if (!prepared_ || quarantined_) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = set_function_control(true, true);
    X86::restore_interrupts(flags);
    return ok;
}

bool MsixDevice::stop() {
    if (quarantined_) return false;
    if (!prepared_ && !enabled_) return true;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = [&]() {
        if (!identity_present() || !set_function_control(true, true) ||
            !set_entry_mask(true) || !set_function_control(false, true)) return quarantine();
        const bool quiet = pending_clear() && ApicIrq::message_vector_idle(vector_);
        if (!MsiIrq::retire(vector_, owner_, quiet)) return quarantine();
        enabled_ = prepared_ = false;
        vector_ = InvalidVector;
        owner_ = InvalidDeviceId;
        table_ = nullptr;
        pending_ = nullptr;
        index_ = NoQueueVector;
        return true;
    }();
    X86::restore_interrupts(flags);
    return ok;
}

}
