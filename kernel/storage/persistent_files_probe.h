#ifndef YUANXIANGOS_PERSISTENT_FILES_PROBE_H
#define YUANXIANGOS_PERSISTENT_FILES_PROBE_H

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
#include "persistent_files.h"
#include "block_write_policy.h"
#include "virtio_blk.h"
#include "../port.h"

namespace YuanxiangOS::Storage::PersistentFilesProbe {
namespace {
namespace F = PersistentFiles;
namespace W = WritePolicy;
using FS = F::Status;

F::Volume volume{};
uint8_t output[F::MaxImageBytes];
constexpr uint8_t config_initial[] = {'p','o','r','t','=','2','2','\n'};
constexpr uint8_t config_updated[] = {'p','o','r','t','=','8','0','\n'};
constexpr uint8_t event[] = {'b','o','o','t','\n'};
constexpr uint8_t event_combined[] = {'b','o','o','t','\n','b','o','o','t','\n'};

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

bool expect_file(const char* name, const uint8_t* expected, uint32_t length) {
    F::FileInfo info{};
    if (F::stat(volume, name, info) != FS::Ok || info.length != length ||
        !F::same_name(info.name, name)) return false;
    uint32_t transferred = 0;
    if (F::read(volume, name, 0, output, sizeof(output), transferred) != FS::Ok ||
        transferred != length) return false;
    for (uint32_t i = 0; i < length; ++i)
        if (output[i] != expected[i]) return false;
    return true;
}

bool verify_snapshot(bool updated) {
    F::Capacity capacity{};
    F::FileInfo info{};
    bool present = false;
    const uint32_t count = updated ? 2u : 3u;
    const uint32_t used = F::data_offset(count) + sizeof(config_initial) +
                          (updated ? sizeof(event_combined) : sizeof(event));
    if (F::inspect_capacity(volume, capacity) != FS::Ok || capacity.files != count ||
        capacity.used_bytes != used || capacity.free_bytes != F::MaxImageBytes - used)
        return false;
    if (!expect_file("config.ini", updated ? config_updated : config_initial, sizeof(config_initial)))
        return false;
    if (!expect_file("system.log", updated ? event_combined : event,
                     updated ? sizeof(event_combined) : sizeof(event))) return false;
    if (updated) {
        if (F::stat(volume, "empty", info) != FS::NotFound) return false;
    } else if (!expect_file("empty", nullptr, 0)) return false;
    if (F::list(volume, count, info, present) != FS::Ok || present) return false;
    return true;
}

bool test(uint32_t stage) {
    const auto device = VirtioBlk::device_id();
    constexpr uint64_t first = W::FirstWritableSector;
    DeviceInfo info{};
    if (!device || !BlockDevice::inspect(device, info) || !info.online) return false;
    const auto opened = F::open(volume, device, first);
    if (info.geometry.read_only) {
        if (stage != 1 || (opened != FS::Unformatted && opened != FS::Unsupported)) return false;
        const auto result = F::initialize_blank(volume, device, first);
        if (result != FS::ReadOnly && result != FS::Unsupported) return false;
        log("[PERSISTENT-FILES] WRITE AUTHORIZATION REJECTED PASS\r\n");
        return true;
    }
    if (!info.geometry.flush_supported || info.geometry.sector_count != W::FixtureSectors) return false;
    if (stage == 1) {
        if (opened != FS::Unformatted || F::initialize_blank(volume, device, first) != FS::Ok ||
            volume.store.sequence != 2) return false;
        if (F::replace(volume, "config.ini", config_initial, sizeof(config_initial)) != FS::Ok ||
            F::replace(volume, "system.log", event, sizeof(event)) != FS::Ok ||
            F::replace(volume, "empty", nullptr, 0) != FS::Ok ||
            volume.store.sequence != 5 || !verify_snapshot(false)) return false;
        log("[PERSISTENT-FILES] INITIAL FILES COMMITTED PASS\r\n");
    } else if (stage == 2) {
        if (opened != FS::Ok || volume.store.sequence != 5 || !verify_snapshot(false)) return false;
        log("[PERSISTENT-FILES] PREVIOUS FILES RECOVERED PASS\r\n");
        if (F::replace(volume, "config.ini", config_updated, sizeof(config_updated)) != FS::Ok ||
            F::append(volume, "system.log", event, sizeof(event)) != FS::Ok ||
            F::remove(volume, "empty") != FS::Ok || volume.store.sequence != 8 ||
            !verify_snapshot(true)) return false;
        log("[PERSISTENT-FILES] UPDATED FILES COMMITTED PASS\r\n");
    } else if (stage == 3) {
        if (opened != FS::Ok || volume.store.sequence != 8 || !verify_snapshot(true)) return false;
        log("[PERSISTENT-FILES] UPDATED FILES RECOVERED PASS\r\n");
        return true;
    } else return false;

    const auto generation = volume.store.generation;
    const auto sequence = volume.store.sequence;
    if (!VirtioBlk::stop() || !VirtioBlk::initialize() || VirtioBlk::device_id() != device) return false;
    F::FileInfo file{};
    if (F::stat(volume, "config.ini", file) != FS::DeviceFailed) return false;
    if (F::replace(volume, "config.ini", config_initial, sizeof(config_initial)) != FS::RecoveryRequired) return false;
    if (F::open(volume, device, first) != FS::Ok || volume.store.generation == generation ||
        volume.store.sequence != sequence || !verify_snapshot(stage == 2)) return false;
    log("[PERSISTENT-FILES] REAL RESET REATTACH RECOVERY PASS\r\n");
    return true;
}

} // namespace

// Invoked only after the shared persistent probe has validated boot policy.
inline void run(uint32_t stage) {
    log("[PERSISTENT-FILES] START\r\n");
    const bool passed = test(stage);
    F::close(volume);
    log(passed ? "[PERSISTENT-FILES] PASS\r\n" : "[PERSISTENT-FILES] TEST FAILED\r\n");
}

} // namespace YuanxiangOS::Storage::PersistentFilesProbe
#endif
#endif
