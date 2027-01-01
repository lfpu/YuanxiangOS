#ifndef YUANXIANGOS_UPDATE_SLOT_STORAGE_H
#define YUANXIANGOS_UPDATE_SLOT_STORAGE_H

#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
#include "../services/update_transaction.h"
#include "../services/update_fixture_layout.h"
#include "virtio_blk.h"

namespace YuanxiangOS::Storage::UpdateSlotStorage {

namespace U = Services::Update;
namespace L = U::FixtureLayout;

// Stable supervisor-owned adapter. Sector padding is deterministic on the
// final partial sector. No arbitrary LBA or path supplied by userspace.
class Backend {
public:
    Backend() = default;
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;

    bool bind(DeviceId device, U::Journal& journal) {
        if (device_ || device != VirtioBlk::device_id()) return false;
        DeviceInfo info{};
        if (!BlockDevice::inspect(device, info) || !info.online ||
            info.geometry.sector_count != L::DiskSectors ||
            info.geometry.sector_bytes != L::SectorBytes ||
            !journal.bound_to(device, info.generation)) return false;
        device_ = device;
        generation_ = info.generation;
        journal_ = &journal;
        return true;
    }

    void unbind() {
        if (leased_) VirtioBlk::fixture_revoke_update_candidate();
        leased_ = false;
        device_ = InvalidDevice;
        generation_ = InvalidGeneration;
        journal_ = nullptr;
        for (auto& byte : buffer_) byte = 0;
    }

    MediaGeneration generation() const { return generation_; }
    U::ImageStorage interface() {
        return {this, current_callback, capacity_callback, write_callback, read_callback, flush_callback};
    }

private:
    bool current(uint64_t generation) const {
        return device_ && journal_ && generation && generation == generation_ &&
               BlockDevice::media_current(device_, generation_);
    }

    static uint64_t first(U::Slot slot) {
        return slot == U::Slot::A ? L::SlotAFirst : L::SlotBFirst;
    }

    bool range(U::Slot slot, uint64_t offset, uint32_t bytes) const {
        return current(generation_) && U::valid_slot(slot) && bytes &&
               bytes <= U::TransferBytes && offset % L::SectorBytes == 0 &&
               offset < L::SlotBytes && bytes <= L::SlotBytes - offset;
    }

    bool write(U::Slot slot, uint64_t offset, const void* data, uint32_t bytes) {
        if (!data || !range(slot, offset, bytes)) return false;
        U::State state{};
        if (journal_->snapshot(state) != U::JournalStatus::Ok ||
            state.phase != U::Phase::Writing || slot != U::inactive(state.active)) return false;
        if (!leased_) {
            if (!VirtioBlk::fixture_grant_update_candidate(*journal_)) return false;
            leased_ = true;
        }
        const uint32_t sectors = (bytes + L::SectorBytes - 1) / L::SectorBytes;
        const auto* source = static_cast<const uint8_t*>(data);
        for (unsigned i = 0; i < sizeof(buffer_); ++i) buffer_[i] = i < bytes ? source[i] : 0;
        return BlockDevice::write(device_, first(slot) + offset / L::SectorBytes,
                                  sectors, buffer_, sizeof(buffer_)) == Result::Ok;
    }

    bool read(U::Slot slot, uint64_t offset, void* data, uint32_t bytes) {
        if (!data || !range(slot, offset, bytes)) return false;
        const uint32_t sectors = (bytes + L::SectorBytes - 1) / L::SectorBytes;
        if (BlockDevice::read(device_, first(slot) + offset / L::SectorBytes,
                              sectors, buffer_, sizeof(buffer_)) != Result::Ok) return false;
        auto* destination = static_cast<uint8_t*>(data);
        for (unsigned i = 0; i < bytes; ++i) destination[i] = buffer_[i];
        return true;
    }

    static bool current_callback(void* context, uint64_t generation) {
        return static_cast<Backend*>(context)->current(generation);
    }
    static bool capacity_callback(void* context, U::Slot slot, uint64_t& bytes) {
        const auto& self = *static_cast<Backend*>(context);
        bytes = 0;
        if (!self.current(self.generation_) || !U::valid_slot(slot)) return false;
        bytes = L::SlotBytes;
        return true;
    }
    static bool write_callback(void* context, U::Slot slot, uint64_t offset, const void* data, uint32_t bytes) {
        return static_cast<Backend*>(context)->write(slot, offset, data, bytes);
    }
    static bool read_callback(void* context, U::Slot slot, uint64_t offset, void* data, uint32_t bytes) {
        return static_cast<Backend*>(context)->read(slot, offset, data, bytes);
    }
    static bool flush_callback(void* context, U::Slot slot) {
        auto& self = *static_cast<Backend*>(context);
        if (!self.leased_ || !U::valid_slot(slot) || !self.current(self.generation_)) return false;
        U::State state{};
        if (self.journal_->snapshot(state) != U::JournalStatus::Ok ||
            state.phase != U::Phase::Writing || slot != U::inactive(state.active)) return false;
        const bool ok = BlockDevice::flush(self.device_) == Result::Ok;
        // Readback needs no write lease. Revoke even if Flush failed.
        VirtioBlk::fixture_revoke_update_candidate();
        self.leased_ = false;
        return ok;
    }

    DeviceId device_ = InvalidDevice;
    MediaGeneration generation_ = InvalidGeneration;
    U::Journal* journal_ = nullptr;
    bool leased_ = false;
    uint8_t buffer_[U::TransferBytes]{};
};

}
#endif
#endif
