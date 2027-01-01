#ifndef YUANXIANGOS_PLATFORM_MSI_VECTOR_REGISTRY_H
#define YUANXIANGOS_PLATFORM_MSI_VECTOR_REGISTRY_H

#include "msi_message.h"
#include "device_irq_registry.h"

namespace YuanxiangOS::Platform::Msi {

constexpr uint8_t InvalidVector = 0;
enum class VectorState : uint8_t { Free, Reserved, Active, Retired, Quarantined };

struct VectorRecord {
    DeviceIrqOwner owner;
    VectorState state;
    DeviceIrqHandler handler;
    void* context;
    DeviceIrqStats stats;
};

// Pure software ownership registry. Caller serializes against interrupt
// delivery on the BSP and independently validates hardware quiescence.
// Retired and quarantined vectors are never recycled during this boot.
class VectorRegistry {
public:
    uint8_t reserve(DeviceIrqOwner owner) {
        if (!owner || dispatching_) return InvalidVector;
        for (const auto& record : records_)
            if (record.owner == owner && record.state != VectorState::Retired) return InvalidVector;
        for (uint8_t i = 0; i < VectorCount; ++i) {
            auto& record = records_[i];
            if (record.state != VectorState::Free) continue;
            record.owner = owner;
            record.state = VectorState::Reserved;
            return FirstVector + i;
        }
        return InvalidVector;
    }

    bool activate(uint8_t vector, DeviceIrqOwner owner, DeviceIrqHandler handler, void* context) {
        auto* record = get(vector);
        if (!record || !owner || !handler || dispatching_ || record->owner != owner ||
            record->state != VectorState::Reserved) return false;
        record->handler = handler;
        record->context = context;
        record->state = VectorState::Active;
        return true;
    }

    bool retire(uint8_t vector, DeviceIrqOwner owner, bool quiesced) {
        auto* record = get(vector);
        if (!record || !owner || dispatching_ || record->owner != owner ||
            (record->state != VectorState::Active && record->state != VectorState::Reserved)) return false;
        record->state = quiesced ? VectorState::Retired : VectorState::Quarantined;
        record->handler = nullptr;
        record->context = nullptr;
        return true;
    }

    bool inspect(uint8_t vector, VectorRecord& output) const {
        output = {};
        if (!valid_vector(vector)) return false;
        output = records_[vector - FirstVector];
        return true;
    }

    bool dispatch(uint8_t vector) {
        auto* record = get(vector);
        if (!record || dispatching_ || record->state != VectorState::Active || !record->handler) return false;
        dispatching_ = true;
        ++record->stats.dispatched;
        const bool claimed = record->handler(record->context);
        if (claimed) ++record->stats.handled;
        else ++record->stats.unclaimed;
        dispatching_ = false;
        return claimed;
    }

private:
    VectorRecord* get(uint8_t vector) {
        return valid_vector(vector) ? &records_[vector - FirstVector] : nullptr;
    }
    VectorRecord records_[VectorCount]{};
    bool dispatching_ = false;
};

}
#endif
