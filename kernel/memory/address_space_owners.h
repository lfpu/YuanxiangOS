#ifndef YUANXIANGOS_MEMORY_ADDRESS_SPACE_OWNERS_H
#define YUANXIANGOS_MEMORY_ADDRESS_SPACE_OWNERS_H

#include <stdint.h>

namespace YuanxiangOS::Memory::Smp {

// Lifetime-bound hardware ownership metadata. Every operation requires
// the production AddressSpace lock. No internal lock or hardware access.
// A single CPU may activate a private directory through the ordinary VMM
// API. Shared execution requires a separate acknowledged shootdown path.
class AddressSpaceOwners {
public:
    bool initialize(uintptr_t directory) noexcept {
        if (directory_ || !directory || (directory & 4095u)) return false;
        directory_ = directory;
        return true;
    }

    bool can_enter(uint32_t apic_id) const noexcept {
        return directory_ && !retiring_ && !shared_reserved_ && (!active_ || owner_ == apic_id);
    }

    bool enter(uint32_t apic_id) noexcept {
        if (!can_enter(apic_id)) return false;
        owner_ = apic_id;
        active_ = true;
        return true;
    }

    // Invoke only after switching CR3 away from this directory.
    bool leave(uint32_t apic_id) noexcept {
        if (!active_ || owner_ != apic_id || retiring_) return false;
        active_ = false;
        owner_ = 0;
        return true;
    }

    bool can_edit(uint32_t apic_id) const noexcept {
        return directory_ && !retiring_ && !shared_reserved_ && (!active_ || owner_ == apic_id);
    }

    bool can_retire() const noexcept {
        return directory_ && !active_ && !retiring_ && !shared_reserved_;
    }

    bool begin_retirement() noexcept {
        if (!can_retire()) return false;
        retiring_ = true;
        return true;
    }

    // Invoke only after complete successful destruction. Failed retirement
    // remains irreversible; the registry slot must not be reused.
    bool finish_retirement() noexcept {
        if (!directory_ || active_ || !retiring_) return false;
        directory_ = 0;
        owner_ = 0;
        retiring_ = false;
        return true;
    }

    // Reserve a directory for an external shared-execution protocol.
    // Ordinary activation, edits and retirement are excluded until that
    // protocol proves all participants have departed and invalidated.
    bool reserve_shared() noexcept {
        if (!can_retire()) return false;
        shared_reserved_ = true;
        return true;
    }

    bool release_shared() noexcept {
        if (!directory_ || active_ || retiring_ || !shared_reserved_) return false;
        shared_reserved_ = false;
        return true;
    }

    bool shared_reserved() const noexcept { return shared_reserved_; }
    uintptr_t directory() const noexcept { return directory_; }
    bool active() const noexcept { return active_; }
    bool retiring() const noexcept { return retiring_; }
    bool owned_by(uint32_t apic_id) const noexcept {
        return active_ && owner_ == apic_id;
    }

private:
    uintptr_t directory_ = 0;
    uint32_t owner_ = 0;
    bool active_ = false;
    bool retiring_ = false;
    bool shared_reserved_ = false;
};

}
#endif
