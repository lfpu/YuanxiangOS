#include "msi_device.h"
#include "apic_irq.h"
#include "dma.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Platform::Msi {

bool MsiDevice::identity_present() const {
    DeviceRecord record{};
    if (!owner_ || !devices().inspect(owner_, record) ||
        record.presence != DevicePresence::Present || record.state != DeviceState::Active ||
        record.driver == DriverKind::None) return false;
    const uint32_t identity = PCI::read32(device_, 0);
    const uint32_t type = PCI::read32(device_, 8);
    return uint16_t(identity) == device_.vendor && uint16_t(identity >> 16) == device_.device &&
           uint8_t(type >> 24) == device_.class_code && uint8_t(type >> 16) == device_.subclass;
}

bool MsiDevice::set_control(bool enabled) {
    if (!identity_present() || !capability_.offset) return false;
    const uint8_t offset = capability_.offset + 2u;
    const uint16_t before = PCI::read16(device_, offset);
    if (before == UINT16_MAX || ((before ^ capability_.control) & 0x18eu)) return false;
    // Multiple Message Enable must remain zero (exactly one message).
    const uint16_t requested = uint16_t((before & ~0x71u) | (enabled ? 1u : 0u));
    PCI::write16(device_, offset, requested);
    return PCI::read16(device_, offset) == requested;
}

bool MsiDevice::mask_messages(bool masked) {
    if (!identity_present()) return false;
    if (!capability_.per_vector_mask) return true;
    // Keep every unused message masked, even on multi-message hardware.
    const uint32_t requested = masked ? UINT32_MAX : UINT32_MAX & ~1u;
    const uint32_t supported = 1u << ((capability_.control >> 1u) & 7u);
    const uint32_t valid = supported == 32u ? UINT32_MAX : (1u << supported) - 1u;
    const uint32_t before = PCI::read32(device_, capability_.mask_offset);
    // An all-ones mask register may be legitimate. Validate endpoint identity
    // independently rather than treating that value as proof of presence.
    if (!identity_present()) return false;
    PCI::write32(device_, capability_.mask_offset, (before & ~valid) | (requested & valid));
    const uint32_t observed = PCI::read32(device_, capability_.mask_offset);
    return identity_present() && (observed & valid) == (requested & valid);
}

bool MsiDevice::pending_clear() const {
    if (!identity_present()) return false;
    return !capability_.per_vector_mask || !(PCI::read32(device_, capability_.pending_offset) & 1u);
}

bool MsiDevice::quarantine() {
    if (vector_) MsiIrq::retire(vector_, owner_, false);
    prepared_ = enabled_ = false;
    quarantined_ = true;
    return false;
}

bool MsiDevice::fail_preparation() {
    if (!identity_present() || !set_control(false)) return quarantine();
    const bool masked = mask_messages(true);
    const bool quiet = masked && pending_clear() && ApicIrq::message_vector_idle(vector_);
    if (vector_ && !MsiIrq::retire(vector_, owner_, quiet)) return quarantine();
    vector_ = InvalidVector;
    prepared_ = enabled_ = false;
    return false;
}

bool MsiDevice::prepare(DeviceId owner, DeviceIrqHandler handler, void* context) {
    if (prepared_ || enabled_ || quarantined_ || vector_ || !handler || !ApicIrq::active()) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = [&]() {
        DeviceRecord record{};
        if (!devices().inspect(owner, record) || record.state != DeviceState::Active ||
            record.presence != DevicePresence::Present || record.driver == DriverKind::None) return false;
        owner_ = owner;
        device_ = record.pci;
        if (!identity_present()) return false;
        Capabilities caps{};
        const auto read8 = [&](unsigned offset) { return PCI::read8(device_, uint8_t(offset)); };
        const auto read16 = [&](unsigned offset) { return PCI::read16(device_, uint8_t(offset)); };
        const auto read32 = [&](unsigned offset) { return PCI::read32(device_, uint8_t(offset)); };
        if (!discover(read8, read16, read32, caps) || !caps.msi.offset ||
            (caps.msi.control & 1u) || (caps.msix.offset && (caps.msix.control & 0x8000u))) return false;
        const uint16_t command = PCI::read16(device_, 4);
        if (command == UINT16_MAX || (command & 0x406u) != 0x406u) return false;
        capability_ = caps.msi;
        uint32_t destination = 0;
        if (!ApicIrq::message_destination(destination)) return false;
        vector_ = MsiIrq::reserve(owner_);
        if (!vector_) return false;
        Message message{};
        if (!encode_message(destination, vector_, message) || !set_control(false) ||
            !mask_messages(true)) return fail_preparation();
        const uint8_t address = capability_.offset + 4u;
        PCI::write32(device_, address, message.address_low);
        if (capability_.address64) PCI::write32(device_, address + 4u, message.address_high);
        PCI::write16(device_, capability_.message_data_offset, uint16_t(message.data));
        DmaBuffer::barrier();
        if (PCI::read32(device_, address) != message.address_low ||
            (capability_.address64 && PCI::read32(device_, address + 4u) != message.address_high) ||
            PCI::read16(device_, capability_.message_data_offset) != message.data ||
            !pending_clear() || !MsiIrq::activate(vector_, owner_, handler, context)) return fail_preparation();
        prepared_ = true;
        return true;
    }();
    X86::restore_interrupts(flags);
    return ok;
}

bool MsiDevice::enable() {
    if (!prepared_ || enabled_ || quarantined_) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = [&]() {
        if (!identity_present() || !pending_clear()) return fail_preparation();
        enabled_ = true;
        if (!set_control(true) || !mask_messages(false)) return fail_preparation();
        return true;
    }();
    X86::restore_interrupts(flags);
    return ok;
}

bool MsiDevice::mask_delivery() {
    if (!prepared_ || quarantined_) return false;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = set_control(false) && mask_messages(true);
    X86::restore_interrupts(flags);
    return ok;
}

bool MsiDevice::stop() {
    if (quarantined_) return false;
    if (!prepared_ && !enabled_) return true;
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = [&]() {
        if (!mask_delivery()) return quarantine();
        if (!MsiIrq::retire(vector_, owner_, pending_clear() && ApicIrq::message_vector_idle(vector_))) return quarantine();
        prepared_ = enabled_ = false;
        vector_ = InvalidVector;
        owner_ = InvalidDeviceId;
        return true;
    }();
    X86::restore_interrupts(flags);
    return ok;
}

}
