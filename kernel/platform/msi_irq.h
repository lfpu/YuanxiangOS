#ifndef YUANXIANGOS_PLATFORM_MSI_IRQ_H
#define YUANXIANGOS_PLATFORM_MSI_IRQ_H

#include "msi_vector_registry.h"
#include "device_registry.h"

namespace YuanxiangOS::Platform::MsiIrq {

// Trusted BSP main-context operations. Reservation and activation do not
// program hardware. The device owner must independently ensure its source
// is disabled before configuring a message or retiring a vector.
uint8_t reserve(DeviceId owner);
bool activate(uint8_t vector, DeviceId owner, DeviceIrqHandler handler, void* context);
bool retire(uint8_t vector, DeviceId owner, bool source_quiesced);
bool inspect(uint8_t vector, Msi::VectorRecord& output);

// Called only for dedicated DPL0 message interrupt gates. Hardware ISR
// validation and EOI remain the responsibility of the Local APIC backend.
void dispatch(uint8_t vector);

}
#endif
