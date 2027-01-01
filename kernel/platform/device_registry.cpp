#include "device_registry.h"

namespace YuanxiangOS::Platform {
namespace {
DeviceRegistry registry;

bool same_location(const PCIDevice& a, const PCIDevice& b) {
    return a.bus == b.bus && a.slot == b.slot && a.function == b.function;
}

bool same_identity(const PCIDevice& a, const PCIDevice& b) {
    return same_location(a, b) && a.vendor == b.vendor && a.device == b.device &&
           a.class_code == b.class_code && a.subclass == b.subclass;
}

bool valid_resource(uint8_t bar, const PCIMemoryResource& r) {
    if (bar >= 6 || (r.address64 && bar == 5) || !r.base || r.length < 16 ||
        (r.length & (r.length - 1)) || (r.base & (r.length - 1)) ||
        r.length > UINT64_MAX - r.base) return false;
    if (!r.address64 && (r.base >= 0x100000000ULL || r.length > 0x100000000ULL - r.base)) return false;
    return true;
}

bool overlaps(uint64_t a, uint64_t alen, uint64_t b, uint64_t blen) {
    return a < b + blen && b < a + alen;
}

bool owns_resources(DeviceState state) {
    return state == DeviceState::Probing || state == DeviceState::Active || state == DeviceState::Quarantined;
}
}

DeviceRegistry& devices() { return registry; }

DeviceRecord* DeviceRegistry::get(DeviceId id) {
    return id && id <= count_ ? &records_[id - 1] : nullptr;
}
const DeviceRecord* DeviceRegistry::get(DeviceId id) const {
    return id && id <= count_ ? &records_[id - 1] : nullptr;
}

DeviceId DeviceRegistry::find(const PCIDevice& pci) const {
    for (uint32_t i = 0; i < count_; ++i)
        if (same_identity(records_[i].pci, pci)) return records_[i].id;
    return InvalidDeviceId;
}

DeviceId DeviceRegistry::discover(const PCIDevice& pci) {
    if (pci.slot >= 32 || pci.function >= 8 || !pci.vendor || pci.vendor == 0xffffu) return InvalidDeviceId;
    for (uint32_t i = 0; i < count_; ++i) {
        if (!same_location(records_[i].pci, pci)) continue;
        // A changed identity at an existing BDF is not supported hotplug.
        if (!same_identity(records_[i].pci, pci)) {
            update_presence(records_[i], DevicePresence::IdentityChanged);
            return InvalidDeviceId;
        }
        return records_[i].presence == DevicePresence::Present ? records_[i].id : InvalidDeviceId;
    }
    if (count_ >= MaxRegisteredDevices) return InvalidDeviceId;
    auto& record = records_[count_];
    record = {};
    record.id = ++count_;
    record.pci = pci;
    record.state = DeviceState::Discovered;
    record.presence = DevicePresence::Present;
    publish_event(record.id, DeviceEventKind::Discovered);
    return record.id;
}

void DeviceRegistry::update_presence(DeviceRecord& record, DevicePresence presence) {
    if (record.presence == presence || record.presence == DevicePresence::IdentityChanged) return;
    // Never promote an unavailable historical identity back to Present.
    if (presence == DevicePresence::Present) return;
    record.presence = presence;
    publish_event(record.id, presence == DevicePresence::Missing ?
        DeviceEventKind::Missing : DeviceEventKind::IdentityChanged);
}

bool DeviceRegistry::observe_presence(DeviceId id, const PCIDevice* observed) {
    auto* record = get(id);
    if (!record) return false;
    if (observed && !same_location(record->pci, *observed)) return false;
    // Presence loss is latched. Matching vendor/device IDs after an absence
    // are insufficient to prove that the original physical device returned.
    if (record->presence == DevicePresence::IdentityChanged) return true;
    if (!observed) {
        update_presence(*record, DevicePresence::Missing);
        return true;
    }
    if (!same_identity(record->pci, *observed)) {
        update_presence(*record, DevicePresence::IdentityChanged);
        return true;
    }
    return true;
}

bool DeviceRegistry::inspect(DeviceId id, DeviceRecord& output) const {
    const auto* record = get(id);
    if (!record) return false;
    output = *record;
    return true;
}

bool DeviceRegistry::enumerate(uint32_t index, DeviceRecord& output) const {
    return index < count_ && inspect(index + 1, output);
}

bool DeviceRegistry::begin_probe(DeviceId id, DriverKind driver) {
    auto* record = get(id);
    if (!record || driver == DriverKind::None || record->presence != DevicePresence::Present) return false;
    if (record->state != DeviceState::Discovered && record->state != DeviceState::Stopped &&
        record->state != DeviceState::Failed) return false;
    record->driver = driver;
    record->state = DeviceState::Probing;
    record->error = DeviceError::None;
    record->resource_count = 0;
    for (auto& resource : record->resources) resource = {};
    return true;
}

bool DeviceRegistry::add_resource(DeviceId id, DriverKind driver, uint8_t bar, const PCIMemoryResource& resource) {
    auto* record = get(id);
    if (!record || driver == DriverKind::None || record->driver != driver ||
        record->state != DeviceState::Probing || record->presence != DevicePresence::Present ||
        !valid_resource(bar, resource)) return false;
    for (uint32_t i = 0; i < record->resource_count; ++i) {
        const auto& existing = record->resources[i];
        if (existing.bar == bar) {
            return existing.base == resource.base && existing.length == resource.length &&
                   existing.address64 == resource.address64 && existing.prefetchable == resource.prefetchable;
        }
        if ((existing.address64 && existing.bar + 1 == bar) ||
            (resource.address64 && bar + 1 == existing.bar) ||
            overlaps(existing.base, existing.length, resource.base, resource.length)) return false;
    }
    // Active, probing and quarantined devices retain exclusive resource claims.
    for (uint32_t i = 0; i < count_; ++i) {
        const auto& other = records_[i];
        if (other.id == id || !owns_resources(other.state)) continue;
        for (uint32_t j = 0; j < other.resource_count; ++j) {
            const auto& existing = other.resources[j];
            if (overlaps(existing.base, existing.length, resource.base, resource.length)) return false;
        }
    }
    if (record->resource_count >= MaxDeviceResources) return false;
    record->resources[record->resource_count++] = {resource.base, resource.length, bar, resource.address64, resource.prefetchable};
    return true;
}

bool DeviceRegistry::activate(DeviceId id, DriverKind driver) {
    auto* record = get(id);
    if (!record || driver == DriverKind::None || record->driver != driver || record->state != DeviceState::Probing) return false;
    if (record->presence != DevicePresence::Present) return false;
    record->state = DeviceState::Active;
    return true;
}

bool DeviceRegistry::stop(DeviceId id, DriverKind driver, bool quiesced) {
    auto* record = get(id);
    if (!record || driver == DriverKind::None || record->driver != driver ||
        (record->state != DeviceState::Active && record->state != DeviceState::Probing)) return false;
    // Missing hardware cannot supply a trustworthy quiescence observation.
    quiesced = quiesced && record->presence == DevicePresence::Present;
    record->state = quiesced ? DeviceState::Stopped : DeviceState::Quarantined;
    record->error = quiesced ? DeviceError::None : DeviceError::ResetUnconfirmed;
    return true;
}

bool DeviceRegistry::fail(DeviceId id, DriverKind driver, DeviceError error, bool quiesced) {
    auto* record = get(id);
    if (!record || driver == DriverKind::None || record->driver != driver || error == DeviceError::None ||
        (record->state != DeviceState::Probing && record->state != DeviceState::Active)) return false;
    quiesced = quiesced && record->presence == DevicePresence::Present;
    record->state = quiesced ? DeviceState::Failed : DeviceState::Quarantined;
    record->error = quiesced ? error : DeviceError::ResetUnconfirmed;
    return true;
}

bool DeviceRegistry::resource_probe_allowed(const PCIDevice& pci) const {
    const auto id = find(pci);
    const auto* record = get(id);
    // Unknown devices cannot be used through this guarded interface.
    return record && record->presence == DevicePresence::Present && record->state == DeviceState::Probing;
}

}
