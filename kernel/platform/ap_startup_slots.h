#ifndef YUANXIANGOS_PLATFORM_AP_STARTUP_SLOTS_H
#define YUANXIANGOS_PLATFORM_AP_STARTUP_SLOTS_H

#include <stdint.h>
#include "cpu_runtime_table.h"
#include "ap_trampoline_memory.h"

namespace YuanxiangOS::Platform::ApStartup {

// Planning only: no physical memory ownership is granted by this class.
// A future isolated ELF image must deliver each selected page separately.
constexpr uint32_t SlotBase = 0x70000;
constexpr uint32_t SlotCount = CpuRuntime::MaxRuntimeCpus - 1;
constexpr uint32_t SlotBytes = TrampolinePageBytes;
constexpr uint32_t SlotEnd = SlotBase + SlotCount * SlotBytes;
static_assert(SlotCount == 7);
static_assert(SlotEnd == 0x77000);
static_assert(SlotBase >= LowMemoryStart && SlotEnd <= LowMemoryEnd);

enum class SlotState : uint8_t {
    Empty,
    Planned,
    Published,
    Parked,
    Uncertain
};

struct StartupSlot {
    uint32_t logical_id;
    uint32_t apic_id;
    uint32_t address;
    uint8_t vector;
    SlotState state;
};

// BSP-owned planning and lifecycle accounting. A published slot cannot
// be reassigned, restored or reused even when startup has timed out.
class StartupSlots {
public:
    StartupSlots() = default;
    StartupSlots(const StartupSlots&) = delete;
    StartupSlots& operator=(const StartupSlots&) = delete;

    bool initialize(const CpuRuntime::Table& table) {
        if (initialized_ || !table.initialized() || !table.count() ||
            table.count() > CpuRuntime::MaxRuntimeCpus || table.online_count() != 1)
            return false;
        const auto* bsp = table.get(0);
        if (!bsp || bsp->apic_id >= 255u || bsp->state != CpuRuntime::State::BootstrapOnline)
            return false;
        // Validate the entire topology before writing any plan state.
        for (uint32_t id = 1; id < table.count(); ++id) {
            const auto* cpu = table.get(id);
            if (!cpu || cpu->logical_id != id || cpu->apic_id >= 255u ||
                cpu->apic_id == bsp->apic_id || cpu->state != CpuRuntime::State::Discovered)
                return false;
        }
        for (uint32_t id = 1; id < table.count(); ++id) {
            const uint32_t address = SlotBase + (id - 1) * SlotBytes;
            uint8_t vector = 0;
            if (!startup_vector(address, vector)) return false;
            slots_[id - 1] = {id, table.get(id)->apic_id, address, vector, SlotState::Planned};
        }
        count_ = table.count() - 1;
        initialized_ = true;
        return true;
    }

    bool initialized() const { return initialized_; }
    uint32_t count() const { return count_; }
    const StartupSlot* get(uint32_t logical_id) const {
        return initialized_ && logical_id && logical_id <= count_ ? &slots_[logical_id - 1] : nullptr;
    }

    bool publish(uint32_t logical_id, uint32_t apic_id) {
        return transition(logical_id, apic_id, SlotState::Planned, SlotState::Published);
    }
    bool confirm_parked(uint32_t logical_id, uint32_t apic_id) {
        return transition(logical_id, apic_id, SlotState::Published, SlotState::Parked);
    }
    bool mark_uncertain(uint32_t logical_id, uint32_t apic_id) {
        return transition(logical_id, apic_id, SlotState::Published, SlotState::Uncertain);
    }
    uint32_t count_state(SlotState state) const {
        uint32_t result = 0;
        for (uint32_t i = 0; i < count_; ++i)
            if (slots_[i].state == state) ++result;
        return result;
    }

private:
    bool transition(uint32_t logical_id, uint32_t apic_id, SlotState expected, SlotState next) {
        if (!get(logical_id)) return false;
        auto& slot = slots_[logical_id - 1];
        if (slot.apic_id != apic_id || slot.state != expected) return false;
        slot.state = next;
        return true;
    }
    StartupSlot slots_[SlotCount]{};
    uint32_t count_ = 0;
    bool initialized_ = false;
};

}
#endif
