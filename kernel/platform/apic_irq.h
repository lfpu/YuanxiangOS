#ifndef YUANXIANGOS_PLATFORM_APIC_IRQ_H
#define YUANXIANGOS_PLATFORM_APIC_IRQ_H

#include <stdint.h>

namespace YuanxiangOS::Platform::ApicIrq {

// Boot-time single-BSP interrupt-controller transition.
// Retain the PIT clock source and existing IRQ/vector ABI.
void configure_from_boot();
bool active();
#if defined(YUANXIANGOS_AP_STARTUP_FIXTURE)
// Acceptance-only, one INIT and one SIPI to the published AP target.
bool send_startup_message(uint32_t destination, bool startup);
#if defined(YUANXIANGOS_AP_MULTI_FIXTURE)
// Dedicated multi-AP startup delivery. BSP only, one attempt per phase.
bool send_multi_startup_message(uint32_t logical_id, uint32_t destination, bool startup, bool published);
#endif
#endif

// Restricted xAPIC message interrupt operations for vectors 0x50-0x5f.
// All operations are serialized on the BSP; no arbitrary APIC MMIO API.
bool message_destination(uint32_t& destination);

// Read back an existing legacy IOAPIC route without changing delivery.
// Restricted to the authorized BSP. Unsupported targets fail closed.
bool verify_legacy_affinity(uint8_t irq,uint32_t logical_id);
bool message_vector_idle(uint8_t vector);
bool begin_message(uint8_t vector);
void acknowledge_message(uint8_t vector);
bool set_enabled(uint8_t irq, bool enabled);
bool enabled(uint8_t irq);
bool begin(uint32_t irq);
void acknowledge(uint32_t irq);
uint64_t delivered(uint8_t irq);
bool verify_timer();

// Restricted read-only Local APIC timer register access.
// Access remains owned by the active interrupt controller.
bool read_timer_register(uint32_t offset, uint32_t& value);

// Explicit boot-time takeover of a masked legacy Local APIC timer.
// Retains the existing PIT interrupt route. Does not restore firmware phase.
bool acquire_timer();
bool timer_owned();
// Restricted calibration operations on the explicitly owned timer.
// The PIT route remains enabled throughout calibration.
bool start_timer_calibration(uint32_t divisor);
bool stop_timer_calibration();

// Boot-time periodic delivery probe, independent of scheduler ticks.
bool start_timer_periodic_probe(uint32_t divisor, uint32_t initial_count);
bool stop_timer_periodic_probe();

// Restricted BSP one-shot event, independent of scheduler tick ownership.
// The PIT must remain enabled and own scheduler accounting.
// A pending vector must drain before another event can be armed.
bool start_timer_one_shot(uint32_t divisor, uint32_t initial_count);
bool stop_timer_one_shot();
uint64_t one_shot_delivered();
bool handle_timer_interrupt();
uint64_t timer_delivered();

}
#endif
