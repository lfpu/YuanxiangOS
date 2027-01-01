#include "msi_irq.h"
#include "apic_irq.h"
#include "device_irq.h"
#include "pci.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Platform::MsiIrq {
namespace {
Msi::VectorRegistry registry;

bool owner_allowed(DeviceId owner) {
    DeviceRecord record{};
    uint32_t destination=UINT32_MAX;
    if (!ApicIrq::message_destination(destination) || !devices().inspect(owner, record) ||
        record.state != DeviceState::Active || record.presence != DevicePresence::Present ||
        record.driver == DriverKind::None) return false;
    const uint32_t identity = PCI::read32(record.pci, 0);
    const uint32_t type = PCI::read32(record.pci, 8);
    return uint16_t(identity) == record.pci.vendor && uint16_t(identity >> 16) == record.pci.device &&
           uint8_t(type >> 24) == record.pci.class_code && uint8_t(type >> 16) == record.pci.subclass;
}
}

uint8_t reserve(DeviceId owner) {
    const auto flags = X86::save_and_disable_interrupts();
    uint8_t vector = Msi::InvalidVector;
    if (owner_allowed(owner)) {
        vector = registry.reserve(owner);
        if (vector && !ApicIrq::message_vector_idle(vector)) {
            registry.retire(vector, owner, false);
            vector = Msi::InvalidVector;
        }
    }
    X86::restore_interrupts(flags);
    return vector;
}

bool activate(uint8_t vector, DeviceId owner, DeviceIrqHandler handler, void* context) {
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = owner_allowed(owner) && ApicIrq::message_vector_idle(vector) &&
                    registry.activate(vector, owner, handler, context);
    X86::restore_interrupts(flags);
    return ok;
}

bool retire(uint8_t vector, DeviceId owner, bool source_quiesced) {
    const auto flags = X86::save_and_disable_interrupts();
    const bool confirmed = source_quiesced && owner_allowed(owner) && ApicIrq::message_vector_idle(vector);
    const bool retired = registry.retire(vector, owner, confirmed);
    X86::restore_interrupts(flags);
    return retired && confirmed;
}

bool inspect(uint8_t vector, Msi::VectorRecord& output) {
    const auto flags = X86::save_and_disable_interrupts();
    const bool ok = registry.inspect(vector, output);
    X86::restore_interrupts(flags);
    return ok;
}

void dispatch(uint8_t vector) {
    if (!ApicIrq::begin_message(vector)) return;
    // Late interrupts targeting retired vectors receive EOI but never call
    // an old driver callback. No legacy PIC or IOAPIC acknowledgement.
    registry.dispatch(vector);
    ApicIrq::acknowledge_message(vector);
}

}
