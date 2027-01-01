#ifndef YUANXIANGOS_SERVICE_REGISTRY_H
#define YUANXIANGOS_SERVICE_REGISTRY_H

#include <stdint.h>

namespace YuanxiangOS::Services {

constexpr uint32_t MaxServices = 8;
using ServiceId = uint32_t;
constexpr ServiceId InvalidServiceId = 0;

enum class ServiceState : uint32_t {
    Stopped = 0,
    Starting,
    Running,
    Stopping,
    Failed
};

struct ServiceStatus {
    ServiceState state;
    bool configured;
    bool enabled;
    uint32_t pid;
    uint32_t exit_code;
};

// Trusted kernel callbacks only. No user-provided function pointers.
struct ServiceOperations {
    void (*poll)();
    bool (*request_enabled)(bool enabled);
    ServiceStatus (*status)();
};

struct ServiceDescriptor {
    ServiceId id;
    const char* name;
    ServiceOperations operations;
    ServiceId dependencies[MaxServices] = {};
};

// Fixed-capacity boot-lifetime registry. Registration is permitted only
// before sealing. All callbacks execute in serialized kernel context.
class ServiceRegistry {
public:
    bool add(const ServiceDescriptor& descriptor) {
        if (sealed_ || busy_ || count_ >= MaxServices || !descriptor.id ||
            !valid_name(descriptor.name) || !descriptor.operations.poll ||
            !descriptor.operations.request_enabled || !descriptor.operations.status) return false;
        for (uint32_t i = 0; i < count_; ++i) {
            const auto& existing = entries_[i];
            if (existing.id == descriptor.id || equal(existing.name, descriptor.name)) return false;
        }
        entries_[count_++] = descriptor;
        return true;
    }

    bool seal() {
        if (sealed_ || busy_) return false;
        // Validate the dependency graph before exposing any callbacks.
        for (uint32_t i = 0; i < count_; ++i) {
            for (uint32_t d = 0; d < MaxServices; ++d) {
                const ServiceId dependency = entries_[i].dependencies[d];
                if (!dependency) continue;
                if (dependency == entries_[i].id || !find(dependency)) return false;
                for (uint32_t previous = 0; previous < d; ++previous) {
                    if (entries_[i].dependencies[previous] == dependency) return false;
                }
            }
        }
        bool scheduled[MaxServices] = {};
        uint32_t ordered = 0;
        while (ordered < count_) {
            bool progress = false;
            for (uint32_t i = 0; i < count_; ++i) {
                if (scheduled[i]) continue;
                bool eligible = true;
                for (const ServiceId dependency : entries_[i].dependencies) {
                    if (!dependency) continue;
                    for (uint32_t j = 0; j < count_; ++j) {
                        if (entries_[j].id == dependency && !scheduled[j]) {
                            eligible = false;
                            break;
                        }
                    }
                    if (!eligible) break;
                }
                if (!eligible) continue;
                poll_order_[ordered++] = i;
                scheduled[i] = true;
                progress = true;
            }
            // A cycle must fail closed without partially activating services.
            if (!progress) return false;
        }
        sealed_ = true;
        return true;
    }

    bool ready() const { return sealed_; }
    uint32_t count() const { return count_; }

    bool enumerate(uint32_t index, ServiceId& id, const char*& name) const {
        id = InvalidServiceId;
        name = nullptr;
        if (!sealed_ || index >= count_) return false;
        id = entries_[index].id;
        name = entries_[index].name;
        return true;
    }

    bool inspect(ServiceId id, ServiceStatus& output) {
        output = {};
        if (!sealed_ || busy_) return false;
        const auto* entry = find(id);
        if (!entry) return false;
        busy_ = true;
        output = entry->operations.status();
        busy_ = false;
        return true;
    }

    bool request_enabled(ServiceId id, bool enabled) {
        if (!sealed_ || busy_) return false;
        const auto* entry = find(id);
        if (!entry) return false;
        busy_ = true;
        const bool accepted = entry->operations.request_enabled(enabled);
        busy_ = false;
        return accepted;
    }

    bool poll() {
        if (!sealed_ || busy_) return false;
        busy_ = true;
        // Dependencies determine execution order, not runtime health gating.
        // Always allow dependent services to process teardown and recovery.
        for (uint32_t i = 0; i < count_; ++i) entries_[poll_order_[i]].operations.poll();
        busy_ = false;
        return true;
    }

private:
    static bool valid_name(const char* name) {
        if (!name || !*name) return false;
        for (unsigned i = 0; i < 24; ++i) {
            const char c = name[i];
            if (!c) return true;
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
        }
        return false;
    }

    static bool equal(const char* a, const char* b) {
        while (*a && *a == *b) { ++a; ++b; }
        return *a == *b;
    }

    const ServiceDescriptor* find(ServiceId id) const {
        if (!id) return nullptr;
        for (uint32_t i = 0; i < count_; ++i)
            if (entries_[i].id == id) return &entries_[i];
        return nullptr;
    }

    ServiceDescriptor entries_[MaxServices]{};
    uint32_t poll_order_[MaxServices] = {};
    uint32_t count_ = 0;
    bool sealed_ = false;
    bool busy_ = false;
};

}
#endif
