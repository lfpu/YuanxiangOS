#ifndef YUANXIANGOS_LISTENER_AUTHORITY_H
#define YUANXIANGOS_LISTENER_AUTHORITY_H

#include <stdint.h>

namespace YuanxiangOS::Net::Sockets {

// Trusted BSP-owned listener authorization. User requests cannot create grants.
// One fixed port per owner, exclusive port ownership, bounded capacity.
// Grants remain valid until explicit owner reclamation.
class ListenerAuthority {
public:
    static constexpr unsigned Capacity = 2;

    bool grant(uint32_t owner, uint16_t port) noexcept {
        if (!owner || !port) return false;
        Entry* available = nullptr;
        for (auto& entry : entries_) {
            if (entry.owner == owner) return entry.port == port;
            if (entry.owner && entry.port == port) return false;
            if (!entry.owner && !available) available = &entry;
        }
        if (!available) return false;
        *available = {owner, port};
        return true;
    }

    bool permits(uint32_t owner, uint16_t port) const noexcept {
        if (!owner || !port) return false;
        for (const auto& entry : entries_)
            if (entry.owner == owner && entry.port == port) return true;
        return false;
    }

    bool has_owner(uint32_t owner) const noexcept {
        if (!owner) return false;
        for (const auto& entry : entries_)
            if (entry.owner == owner) return true;
        return false;
    }

    void release(uint32_t owner) noexcept {
        if (!owner) return;
        for (auto& entry : entries_)
            if (entry.owner == owner) entry = {};
    }

    unsigned count() const noexcept {
        unsigned result = 0;
        for (const auto& entry : entries_) if (entry.owner) ++result;
        return result;
    }

private:
    struct Entry {
        uint32_t owner;
        uint16_t port;
    };
    Entry entries_[Capacity]{};
};

}
#endif
