#ifndef YUANXIANGOS_PERSISTENT_STATE_PROBE_H
#define YUANXIANGOS_PERSISTENT_STATE_PROBE_H

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
#include "logging_service.h"
#include "../storage/block_write_policy.h"
#include "../storage/virtio_blk.h"
#include "../port.h"

namespace YuanxiangOS::Services::PersistentStateProbe {
namespace {
namespace PS = PersistentState;
namespace F = Storage::PersistentFiles;
namespace W = Storage::WritePolicy;
using FS = F::Status;

F::Volume volume{};
constexpr char InitialLog[] = "[runtime] ready; [storage] attached; ";
constexpr char UpdatedLog[] = "[runtime] ready; [storage] attached; [network] ready; ";

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

bool verify(bool updated) {
    F::FileInfo info{};
    uint8_t config[PS::ConfigBytes]{};
    uint32_t transferred = 0;
    if (F::stat(volume, "service.cfg", info) != FS::Ok || info.length != sizeof(config) ||
        F::read(volume, "service.cfg", 0, config, sizeof(config), transferred) != FS::Ok)
        return false;
    PS::Configuration decoded{};
    if (!PS::decode_configuration(config, transferred, decoded) ||
        !decoded.persist_logs || decoded.log_limit != (updated ? 512u : 1024u)) return false;
    const char* expected = updated ? UpdatedLog : InitialLog;
    const uint32_t length = updated ? sizeof(UpdatedLog) - 1 : sizeof(InitialLog) - 1;
    uint8_t actual[PS::LogCapacity]{};
    if (F::stat(volume, "service.log", info) != FS::Ok || info.length != length ||
        F::read(volume, "service.log", 0, actual, sizeof(actual), transferred) != FS::Ok ||
        transferred != length) return false;
    for (uint32_t i = 0; i < length; ++i)
        if (actual[i] != static_cast<uint8_t>(expected[i])) return false;
    F::Capacity capacity{};
    return F::inspect_capacity(volume, capacity) == FS::Ok && capacity.files == 2;
}

bool test(uint32_t stage) {
    const auto device = Storage::VirtioBlk::device_id();
    constexpr uint64_t first = W::FirstWritableSector;
    Storage::DeviceInfo info{};
    if (!device || !Storage::BlockDevice::inspect(device, info) || !info.online) return false;
    const auto opened = F::open(volume, device, first);
    if (info.geometry.read_only) {
        if (stage != 1 || (opened != FS::Unformatted && opened != FS::Unsupported)) return false;
        const auto result = F::initialize_blank(volume, device, first);
        if (result != FS::ReadOnly && result != FS::Unsupported) return false;
        log("[PERSISTENT-STATE] WRITE AUTHORIZATION REJECTED PASS\r\n");
        return true;
    }
    if (!info.geometry.flush_supported || info.geometry.sector_count != W::FixtureSectors) return false;
    using Event = Logging::PersistentEvent;
    if (stage == 1) {
        if (opened != FS::Unformatted || F::initialize_blank(volume, device, first) != FS::Ok)
            return false;
        if (Logging::bind_persistence(volume, 0) != FS::Ok || volume.store.sequence != 2)
            return false;
        if (Logging::record_event(Event::RuntimeReady, 0) != 0) return false;
        if (Logging::configure_persistence({true, 1024}) != FS::Ok || volume.store.sequence != 3)
            return false;
        if (!Logging::record_event(Event::RuntimeReady, 1000) ||
            !Logging::record_event(Event::StorageAttached, 1000)) return false;
        if (Logging::poll_persistence(30999) != FS::Ok || volume.store.sequence != 3)
            return false;
        if (Logging::poll_persistence(31000) != FS::Ok || volume.store.sequence != 4 ||
            !verify(false)) return false;
        const auto stats = Logging::persistence_statistics();
        if (stats.committed_batches != 1 || stats.buffered_bytes || stats.failed ||
            stats.accepted_bytes != sizeof(InitialLog) - 1) return false;
        log("[PERSISTENT-STATE] INITIAL CONFIG AND BATCH COMMITTED PASS\r\n");
    } else if (stage == 2) {
        if (opened != FS::Ok || volume.store.sequence != 4 || !verify(false) ||
            Logging::bind_persistence(volume, 0) != FS::Ok) return false;
        log("[PERSISTENT-STATE] PREVIOUS CONFIG AND LOG RECOVERED PASS\r\n");
        if (Logging::configure_persistence({true, 512}) != FS::Ok || volume.store.sequence != 5)
            return false;
        if (!Logging::record_event(Event::NetworkReady, 1000)) return false;
        if (Logging::poll_persistence(30999) != FS::Ok || volume.store.sequence != 5)
            return false;
        if (Logging::poll_persistence(31000) != FS::Ok || volume.store.sequence != 6 ||
            !verify(true)) return false;
        const auto stats = Logging::persistence_statistics();
        if (stats.committed_batches != 1 || stats.buffered_bytes || stats.failed) return false;
        log("[PERSISTENT-STATE] UPDATED CONFIG AND BATCH COMMITTED PASS\r\n");
    } else if (stage == 3) {
        if (opened != FS::Ok || volume.store.sequence != 6 || !verify(true) ||
            Logging::bind_persistence(volume, 0) != FS::Ok) return false;
        if (Logging::poll_persistence(60000) != FS::Ok || volume.store.sequence != 6)
            return false;
        log("[PERSISTENT-STATE] UPDATED CONFIG AND LOG RECOVERED PASS\r\n");
        return true;
    } else return false;

    const auto generation = volume.store.generation;
    const auto sequence = volume.store.sequence;
    if (!Storage::VirtioBlk::stop() || !Storage::VirtioBlk::initialize() ||
        Storage::VirtioBlk::device_id() != device) return false;
    if (Logging::poll_persistence(62000) != FS::DeviceFailed ||
        !Logging::persistence_statistics().failed) return false;
    if (Logging::record_event(Event::RuntimeReady, 63000) != 0 ||
        Logging::poll_persistence(65000) != FS::RecoveryRequired) return false;
    Logging::unbind_persistence();
    if (F::open(volume, device, first) != FS::Ok || volume.store.generation == generation ||
        volume.store.sequence != sequence || !verify(stage == 2)) return false;
    if (Logging::bind_persistence(volume, 0) != FS::Ok ||
        Logging::persistence_statistics().failed) return false;
    log("[PERSISTENT-STATE] REAL RESET REATTACH RECOVERY PASS\r\n");
    return true;
}

} // namespace

inline void run(uint32_t stage) {
    log("[PERSISTENT-STATE] START\r\n");
    const bool passed = test(stage);
    Logging::unbind_persistence();
    F::close(volume);
    log(passed ? "[PERSISTENT-STATE] PASS\r\n" : "[PERSISTENT-STATE] TEST FAILED\r\n");
}

} // namespace YuanxiangOS::Services::PersistentStateProbe
#endif
#endif
