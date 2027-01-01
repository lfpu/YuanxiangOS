#ifndef YUANXIANGOS_PLATFORM_DEVICE_IRQ_H
#define YUANXIANGOS_PLATFORM_DEVICE_IRQ_H

#include "device_irq_registry.h"
#include "device_registry.h"

namespace YuanxiangOS::Platform::DeviceIrq {

// Trusted BSP main-context operations. Initially restricted to verified
// legacy PIC level-triggered PCI routes. APIC PCI routing requires separate
// platform authorization and is deliberately not inferred from Interrupt Line.
// The driver must mask and acknowledge its device before subscribing or
// unsubscribing. The interrupt callback must acknowledge only its own device.
bool subscribe(DeviceId owner, uint8_t line, DeviceIrqHandler handler, void* context);
bool unsubscribe(DeviceId owner, uint8_t line);
uint8_t subscribers(uint8_t line);
DeviceIrqStats stats(uint8_t line);

// Latched line-wide quarantine. Every subscribed driver must check this
// state in main context and mask its own device before detaching.
DeviceIrqFault fault(uint8_t line);

// Reset only the bounded dispatch budget after main-context progress.
// Consecutive unclaimed counts and quarantine survive checkpoints.
void service_checkpoint();

// Called by the AMD64 interrupt entry before controller EOI.
void dispatch(uint8_t line);

}
#endif
