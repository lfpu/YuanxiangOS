#ifndef YUANXIANGOS_UPDATE_FIXTURE_DEVICE_H
#define YUANXIANGOS_UPDATE_FIXTURE_DEVICE_H

#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#include "../services/update_write_authority.h"
#include "../services/update_storage_boot_policy.h"
#include "../services/update_journal.h"
#include "block_device.h"

namespace YuanxiangOS::Storage::UpdateFixtureDevice {

namespace U = Services::Update;
namespace L = U::FixtureLayout;
namespace BootPolicy = U::StorageBootPolicy;

// This object never performs block I/O from its permission check. The
// journal snapshot is kernel-owned, and snapshot() checks the media epoch.
class Authority {
public:
    bool bind(DeviceId device, MediaGeneration generation, BootPolicy::Mode mode) {
        if (device_ || !device || !generation || !BootPolicy::permits_write(mode)) return false;
        if (!authority_.bind(generation, true)) return false;
        device_ = device;
        generation_ = generation;
        mode_ = mode;
        return true;
    }

    bool grant(U::Journal& journal) {
        if (!device_ || journal_ || mode_ != BootPolicy::Mode::Install ||
            !BlockDevice::media_current(device_, generation_)) return false;
        if (!journal.bound_to(device_, generation_)) return false;
        U::State state{};
        if (journal.snapshot(state) != U::JournalStatus::Ok ||
            !authority_.grant_candidate(generation_, state)) return false;
        journal_ = &journal;
        return true;
    }

    bool permits(uint64_t capacity, uint64_t lba, uint32_t count) {
        if (!device_ || !authority_.permits(generation_, capacity, lba, count)) return false;
        if (L::within(L::JournalFirst, L::JournalSectors, lba, count)) return true;
        if (!journal_ || mode_ != BootPolicy::Mode::Install) return false;
        U::State current{};
        if (!journal_->bound_to(device_, generation_) ||
            journal_->snapshot(current) != U::JournalStatus::Ok ||
            current.phase != U::Phase::Writing || current.revision != authority_.revision()) {
            revoke();
            return false;
        }
        const auto target = U::inactive(current.active);
        const auto first = target == U::Slot::A ? L::SlotAFirst : L::SlotBFirst;
        return L::within(first, L::SlotSectors, lba, count);
    }

    void revoke() {
        journal_ = nullptr;
        authority_.revoke_candidate();
    }

    void unbind() {
        revoke();
        authority_.unbind();
        device_ = InvalidDevice;
        generation_ = InvalidGeneration;
        mode_ = BootPolicy::Mode::Off;
    }

private:
    U::WriteAuthority authority_{};
    U::Journal* journal_ = nullptr;
    DeviceId device_ = InvalidDevice;
    MediaGeneration generation_ = InvalidGeneration;
    BootPolicy::Mode mode_ = BootPolicy::Mode::Off;
};

}
#endif
#endif
