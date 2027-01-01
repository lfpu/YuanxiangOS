#ifndef YUANXIANGOS_PLATFORM_CPU_RUNTIME_TABLE_H
#define YUANXIANGOS_PLATFORM_CPU_RUNTIME_TABLE_H

#include <stdint.h>
#include "../boot/acpi_madt.h"

namespace YuanxiangOS::Platform::CpuRuntime {

// Bound the first SMP implementation independently of firmware discovery.
constexpr uint32_t MaxRuntimeCpus = 8;
constexpr uint32_t InvalidCpuIndex = UINT32_MAX;

enum class State : uint8_t {
    Empty,
    BootstrapOnline,
    Discovered,
    StartupPending,
    Parked,
    StartupUncertain
};

struct CpuEntry {
    uint32_t logical_id;
    uint32_t apic_id;
    State state;
};

// BSP-owned during Phase 5.2. APs must not access or mutate this table.
// A parked AP has executed startup code but is not scheduler-online.
class Table {
public:
    bool initialize(uint32_t bsp_apic_id, const Boot::ACPI::InterruptTopology* topology) {
        if (initialized_) return false;
        if (topology) {
            if (!topology->cpu_count || topology->cpu_count > Boot::ACPI::MaxLocalControllers) return false;
            uint32_t enabled = 0;
            bool bsp_found = false;
            for (uint32_t i = 0; i < topology->cpu_count; ++i) {
                const auto& cpu = topology->cpus[i];
                for (uint32_t j = 0; j < i; ++j) {
                    if (topology->cpus[j].apic_id == cpu.apic_id) return false;
                }
                if (!cpu.enabled) continue;
                ++enabled;
                if (cpu.apic_id == bsp_apic_id) bsp_found = true;
            }
            if (!bsp_found || enabled != topology->enabled_cpu_count) return false;
        }
        entries_[0] = {0, bsp_apic_id, State::BootstrapOnline};
        count_ = 1;
        if (topology) {
            for (uint32_t i = 0; i < topology->cpu_count; ++i) {
                const auto& cpu = topology->cpus[i];
                if (!cpu.enabled || cpu.apic_id == bsp_apic_id) continue;
                if (count_ == MaxRuntimeCpus) {
                    ++excluded_;
                    continue;
                }
                entries_[count_] = {count_, cpu.apic_id, State::Discovered};
                ++count_;
            }
        }
        initialized_ = true;
        return true;
    }

    bool initialized() const { return initialized_; }
    uint32_t count() const { return count_; }
    uint32_t excluded_count() const { return excluded_; }
    uint32_t online_count() const {
        uint32_t result = 0;
        for (uint32_t i = 0; i < count_; ++i) {
            if (entries_[i].state == State::BootstrapOnline) ++result;
        }
        return result;
    }
    uint32_t parked_count() const {
        return count_state(State::Parked);
    }
    uint32_t startup_uncertain_count() const {
        return count_state(State::StartupUncertain);
    }
    uint32_t started_count() const {
        return online_count() + parked_count();
    }

    // Only BSP may record these transitions. They do not authorize IPI
    // delivery or prove a hardware handshake on their own.
    bool begin_startup(uint32_t logical_id, uint32_t apic_id) {
        return transition(logical_id, apic_id, State::Discovered, State::StartupPending);
    }
    bool confirm_parked(uint32_t logical_id, uint32_t apic_id) {
        return transition(logical_id, apic_id, State::StartupPending, State::Parked);
    }
    bool mark_startup_uncertain(uint32_t logical_id, uint32_t apic_id) {
        return transition(logical_id, apic_id, State::StartupPending, State::StartupUncertain);
    }

    const CpuEntry* get(uint32_t logical_id) const {
        return logical_id < count_ ? &entries_[logical_id] : nullptr;
    }
    uint32_t find_apic_id(uint32_t apic_id) const {
        for (uint32_t i = 0; i < count_; ++i) {
            if (entries_[i].apic_id == apic_id) return i;
        }
        return InvalidCpuIndex;
    }

private:
    uint32_t count_state(State state) const {
        uint32_t result = 0;
        for (uint32_t i = 0; i < count_; ++i)
            if (entries_[i].state == state) ++result;
        return result;
    }
    bool transition(uint32_t logical_id, uint32_t apic_id, State expected, State next) {
        if (!initialized_ || !logical_id || logical_id >= count_ ||
            entries_[logical_id].apic_id != apic_id || entries_[logical_id].state != expected) return false;
        entries_[logical_id].state = next;
        return true;
    }

    CpuEntry entries_[MaxRuntimeCpus]{};
    uint32_t count_ = 0;
    uint32_t excluded_ = 0;
    bool initialized_ = false;
};

}
#endif
