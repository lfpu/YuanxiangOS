#ifndef YUANXIANGOS_PLATFORM_DEVICE_IRQ_REGISTRY_H
#define YUANXIANGOS_PLATFORM_DEVICE_IRQ_REGISTRY_H

#include <stdint.h>

namespace YuanxiangOS::Platform {

// Pure software registry for shared device interrupt dispatch.
// This class does not program PIC, IOAPIC, MSI or PCI configuration.
// The integrating controller must serialize every operation against IRQ
// delivery on the BSP. Callbacks must only acknowledge the device and
// publish bounded deferred-work notifications; no blocking or allocation.
using DeviceIrqOwner = uint32_t;
using DeviceIrqHandler = bool (*)(void* context);
constexpr uint8_t DeviceIrqLineCount = 16;
constexpr uint8_t MaxDeviceIrqSubscribers = 8;

struct DeviceIrqStats {
    uint64_t dispatched;
    uint64_t handled;
    uint64_t unclaimed;
};

constexpr uint16_t DeviceIrqUnclaimedLimit = 16;
constexpr uint16_t DeviceIrqBurstLimit = 256;

enum class DeviceIrqFault : uint8_t {
    None,
    UnclaimedStorm,
    DispatchBudgetExceeded
};

class DeviceIrqGuard {
public:
    DeviceIrqFault observe(bool claimed) {
        if (fault_ != DeviceIrqFault::None) return fault_;
        ++burst_;
        if (claimed) consecutive_unclaimed_ = 0;
        else ++consecutive_unclaimed_;
        if (consecutive_unclaimed_ >= DeviceIrqUnclaimedLimit)
            fault_ = DeviceIrqFault::UnclaimedStorm;
        else if (burst_ >= DeviceIrqBurstLimit)
            fault_ = DeviceIrqFault::DispatchBudgetExceeded;
        return fault_;
    }

    void service_checkpoint() { burst_ = 0; }
    DeviceIrqFault fault() const { return fault_; }

private:
    uint16_t burst_ = 0;
    uint16_t consecutive_unclaimed_ = 0;
    DeviceIrqFault fault_ = DeviceIrqFault::None;
};

class DeviceIrqRegistry {
public:
    static constexpr bool eligible_line(uint8_t line) {
        // Keep PIT, keyboard, cascade, RTC, mouse, FPU and legacy ATA
        // outside the initial device-sharing implementation.
        return line == 3 || line == 4 || line == 5 || line == 6 ||
               line == 7 || line == 9 || line == 10 || line == 11;
    }

    bool subscribe(uint8_t line, DeviceIrqOwner owner, DeviceIrqHandler handler, void* context) {
        if (!eligible_line(line) || !owner || !handler || dispatching_) return false;
        // One legacy INTx subscription per device in this initial registry.
        for (const auto& subscribers : slots_)
            for (const auto& entry : subscribers)
                if (entry.owner == owner) return false;
        for (auto& entry : slots_[line]) {
            if (entry.owner) continue;
            entry = {owner, handler, context};
            return true;
        }
        return false;
    }

    bool unsubscribe(uint8_t line, DeviceIrqOwner owner) {
        if (!eligible_line(line) || !owner || dispatching_) return false;
        for (auto& entry : slots_[line]) {
            if (entry.owner != owner) continue;
            entry = {};
            return true;
        }
        return false;
    }

    uint8_t count(uint8_t line) const {
        if (!eligible_line(line)) return 0;
        uint8_t result = 0;
        for (const auto& entry : slots_[line]) if (entry.owner) ++result;
        return result;
    }

    bool dispatch(uint8_t line) {
        if (!eligible_line(line) || dispatching_) return false;
        dispatching_ = true;
        auto& stats = stats_[line];
        ++stats.dispatched;
        bool claimed = false;
        // Never short circuit: multiple devices may assert a shared line.
        for (const auto& entry : slots_[line]) {
            if (entry.owner && entry.handler(entry.context)) claimed = true;
        }
        if (claimed) ++stats.handled;
        else ++stats.unclaimed;
        dispatching_ = false;
        return claimed;
    }

    DeviceIrqStats stats(uint8_t line) const {
        return eligible_line(line) ? stats_[line] : DeviceIrqStats{};
    }

private:
    struct Subscription {
        DeviceIrqOwner owner;
        DeviceIrqHandler handler;
        void* context;
    };
    Subscription slots_[DeviceIrqLineCount][MaxDeviceIrqSubscribers]{};
    DeviceIrqStats stats_[DeviceIrqLineCount]{};
    bool dispatching_ = false;
};

}
#endif
