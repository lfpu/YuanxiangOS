#ifndef YUANXIANGOS_WEB_CONFIGURATION_SLOT_H
#define YUANXIANGOS_WEB_CONFIGURATION_SLOT_H
#include "../../sdk/include/yuanxiangos/web_configuration.h"

namespace YuanxiangOS::Services {

// Serialized kernel-owned one-shot delivery. No filesystem publication.
// Only the trusted service launcher may provision and bind this slot.
class WebConfigurationSlot {
public:
    using Configuration = WebConfiguration::Configuration;
    WebConfigurationSlot() = default;
    WebConfigurationSlot(const WebConfigurationSlot&) = delete;
    WebConfigurationSlot& operator=(const WebConfigurationSlot&) = delete;
    ~WebConfigurationSlot() { clear(); }

    bool provision(const Configuration& value) {
        if (configured_ || owner_ || consumed_ || !WebConfiguration::valid(value)) return false;
        stored_ = value;
        configured_ = true;
        return true;
    }

    bool bind_owner(uint32_t pid) {
        if (!configured_ || consumed_ || owner_ || !pid) return false;
        owner_ = pid;
        return true;
    }

    bool peek(uint32_t pid, Configuration& output) const {
        WebConfiguration::clear(output);
        if (!available(pid)) return false;
        output = stored_;
        return true;
    }

    // Call only after the complete validated user-memory copy succeeds.
    bool consume(uint32_t pid) {
        if (!available(pid)) return false;
        WebConfiguration::clear(stored_);
        consumed_ = true;
        return true;
    }

    void release_owner(uint32_t pid) {
        if (pid && pid == owner_) clear();
    }

    void clear() {
        WebConfiguration::clear(stored_);
        owner_ = 0;
        configured_ = false;
        consumed_ = false;
    }

private:
    Configuration stored_{};
    uint32_t owner_ = 0;
    bool configured_ = false;
    bool consumed_ = false;

    bool available(uint32_t pid) const {
        return configured_ && !consumed_ && pid && pid == owner_;
    }
};
}
#endif
