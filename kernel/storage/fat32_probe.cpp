#include "fat32_probe.h"
#include "fat32.h"
#include "storage_manager.h"
#include "../memory/physical_memory.h"
#include "virtio_blk.h"
#include "../boot/boot_info.h"
#include "../services/serial_management_policy.h"
#include "../port.h"

namespace YuanxiangOS::Storage::Fat32Probe {
namespace {
namespace F = Fat32;
namespace P = PartitionTable;
namespace V = YuanxiangOS::Vfs;
namespace Policy = Services::SerialPolicy;

// Static storage prevents large FAT32 metadata tables on the kernel stack.
P::Table table{};
F::Volume volume{};
uint8_t buffer[V::MaxReadBytes];
constexpr uint64_t PartitionStart = 2048;
constexpr uint64_t PartitionSectors = 70000;
constexpr uint64_t DiskSectors = PartitionStart + PartitionSectors + 16;

enum class Mode { Off, Valid, InvalidBpb, Cycle, MirrorMismatch, Lifecycle, Invalid };

Mode requested() {
    const auto* boot = Boot::info();
    if (!boot || !(boot->flags & (1u << 2)) || !boot->cmdline) return Mode::Off;
    const char* cursor = reinterpret_cast<const char*>(static_cast<uintptr_t>(boot->cmdline));
    Mode mode = Mode::Off;
    bool seen = false;
    while (*cursor) {
        while (Policy::whitespace(*cursor)) ++cursor;
        const char* begin = cursor;
        while (*cursor && !Policy::whitespace(*cursor)) ++cursor;
        if (!Policy::prefix(begin, cursor, "yuanxiangos.fat32_probe")) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (Policy::equals(begin, cursor, "yuanxiangos.fat32_probe=valid")) mode = Mode::Valid;
        else if (Policy::equals(begin, cursor, "yuanxiangos.fat32_probe=invalid-bpb")) mode = Mode::InvalidBpb;
        else if (Policy::equals(begin, cursor, "yuanxiangos.fat32_probe=cycle")) mode = Mode::Cycle;
        else if (Policy::equals(begin, cursor, "yuanxiangos.fat32_probe=mirror-mismatch")) mode = Mode::MirrorMismatch;
        else if (Policy::equals(begin, cursor, "yuanxiangos.fat32_probe=lifecycle")) mode = Mode::Lifecycle;
        else return Mode::Invalid;
    }
    return mode;
}

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

constexpr uint8_t pattern(uint32_t offset) {
    return static_cast<uint8_t>(offset * 29u + (offset >> 8u) * 17u + 0x53u);
}

bool equal_name(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

bool verify_data(uint32_t offset, uint32_t bytes) {
    for (uint32_t i = 0; i < bytes; ++i)
        if (buffer[i] != pattern(offset + i)) return false;
    for (uint32_t i = bytes; i < sizeof(buffer); ++i)
        if (buffer[i] != 0xcc) return false;
    return true;
}

void reset_buffer() {
    for (auto& byte : buffer) byte = 0xcc;
}

bool verify_volume(Mode mode) {
    constexpr char mount_path[] = "/Documents";
    constexpr char file_path[] = "/Documents/DATA/PAYLOAD.BIN";
    V::NodeInfo info{};
    bool present = false;
    uint32_t transferred = 0;
    if (V::stat(mount_path, info) != V::Result::Ok || !info.directory) return false;
    if (V::stat(file_path, info) != V::Result::Ok || info.directory || info.size != 1300) return false;
    if (mode == Mode::Cycle || mode == Mode::MirrorMismatch) {
        reset_buffer();
        if (V::read_path(file_path, 0, buffer, 1300, transferred) != V::Result::IoError || transferred) return false;
        for (auto byte : buffer) if (byte != 0xcc) return false;
        log(mode == Mode::Cycle ? "[FAT32-PROBE] CYCLIC CHAIN REJECTED PASS\r\n" :
                                 "[FAT32-PROBE] FAT MIRROR MISMATCH REJECTED PASS\r\n");
        return true;
    }
    constexpr const char* names[] = {"DATA", "EMPTY.TXT", "ZERO.BIN"};
    for (uint32_t i = 0; i < 3; ++i) {
        if (V::list(mount_path, i, info, present) != V::Result::Ok || !present ||
            !equal_name(info.name, names[i]) || info.directory != (i == 0)) return false;
    }
    if (V::list(mount_path, 3, info, present) != V::Result::Ok || present) return false;
    if (V::stat("/Documents/data/payload.bin", info) != V::Result::Ok || info.size != 1300) return false;
    if (V::stat("/Documents/MISSING.TXT", info) != V::Result::NotFound) return false;
    if (V::stat("/Documents/EMPTY.TXT/CHILD", info) != V::Result::NotDirectory) return false;
    log("[FAT32-PROBE] DIRECTORY AND SHORT NAME LOOKUP PASS\r\n");
    reset_buffer();
    if (V::read_path("/Documents/EMPTY.TXT", 0, buffer, 32, transferred) != V::Result::Ok || transferred) return false;
    if (!verify_data(0, 0)) return false;
    V::FileHandle handle = V::InvalidHandle;
    if (V::open(file_path, handle) != V::Result::Ok) return false;
    bool passed = F::unmount(volume) == V::Result::Busy;
    const auto cache_before = V::cache_statistics();
    reset_buffer();
    if (V::read(handle, buffer, 1300, transferred) != V::Result::Ok ||
        transferred != 1300 || !verify_data(0, 1300)) passed = false;
    if (V::read(handle, buffer, 1, transferred) != V::Result::Ok || transferred) passed = false;
    if (V::seek(handle, 500) != V::Result::Ok) passed = false;
    reset_buffer();
    if (V::read(handle, buffer, 600, transferred) != V::Result::Ok ||
        transferred != 600 || !verify_data(500, 600)) passed = false;
    reset_buffer();
    if (V::read_at(handle, 1299, buffer, sizeof(buffer), transferred) != V::Result::Ok ||
        transferred != 1 || !verify_data(1299, 1)) passed = false;
    const auto cache_after = V::cache_statistics();
    if (cache_after.fills - cache_before.fills != 1 ||
        cache_after.misses - cache_before.misses != 1 ||
        cache_after.hits - cache_before.hits != 2 ||
        cache_after.resident_pages != cache_before.resident_pages + 1) passed = false;
    if (passed) log("[FAT32-PROBE] PAGE CACHE FILL AND SHARED HITS PASS\r\n");
    if (V::close(handle) != V::Result::Ok) passed = false;
    if (V::read(handle, buffer, 1, transferred) != V::Result::InvalidHandle) passed = false;
    if (passed) log("[FAT32-PROBE] FRAGMENTED DATA EOF AND HANDLE LIFECYCLE PASS\r\n");
    return passed;
}

bool verify_managed_lifecycle(DeviceId device) {
    namespace M = StorageManager;
    constexpr char path[] = "/Documents";
    constexpr char file[] = "/Documents/DATA/PAYLOAD.BIN";
    const uint32_t baseline_mounts = V::mount_count();
    const uint32_t baseline_volumes = M::count();
    const uint32_t baseline_devices = BlockDevice::count();
    const auto baseline_memory = Memory::PhysicalMemory::stats();
    const auto baseline_cache = V::cache_statistics();
    for (unsigned cycle = 0; cycle < 3; ++cycle) {
        M::VolumeId old_volume = M::InvalidVolume;
        V::FileHandle old_file = V::InvalidHandle;
        V::FileHandle empty_file = V::InvalidHandle;
        M::VolumeInfo info{};
        bool passed = M::mount_fat32(device, 1, path, old_volume) == V::Result::Ok;
        if (passed) passed = M::inspect(old_volume, info) && info.state == M::State::Mounted;
        const auto generation = info.generation;
        if (passed) passed = V::open(file, old_file) == V::Result::Ok;
        if (passed) passed = V::open("/Documents/EMPTY.TXT", empty_file) == V::Result::Ok;
        uint32_t transferred = 0;
        if (passed) {
            reset_buffer();
            passed = V::read(old_file, buffer, 1300, transferred) == V::Result::Ok &&
                     transferred == 1300 && verify_data(0, 1300) &&
                     M::unmount(old_volume) == V::Result::Busy;
        }
        if (passed) {
            const auto before = V::cache_statistics();
            reset_buffer();
            passed = before.resident_pages == baseline_cache.resident_pages + 1 &&
                     V::read_at(old_file, 500, buffer, 600, transferred) == V::Result::Ok &&
                     transferred == 600 && verify_data(500, 600);
            const auto after = V::cache_statistics();
            passed = passed && after.hits == before.hits + 1 && after.fills == before.fills;
        }
        // Complete a real hardware stop and rebind between filesystem requests.
        // This exercises attachment generation rather than an observed read error.
        if (passed) {
            passed = VirtioBlk::stop() && !VirtioBlk::ready();
            if (passed) {
                const auto released = Memory::PhysicalMemory::stats();
                passed = released.allocated_pages < baseline_memory.allocated_pages &&
                         released.free_pages > baseline_memory.free_pages;
                const bool restarted = VirtioBlk::initialize();
                passed = passed && restarted && VirtioBlk::ready() &&
                         VirtioBlk::device_id() == device;
            }
        }
        if (passed) {
            DeviceInfo current{};
            passed = BlockDevice::inspect(device, current) && current.online &&
                     current.generation != generation && current.geometry.read_only;
            V::NodeInfo node{};
            bool present = false;
            reset_buffer();
            passed = passed && V::read(old_file, buffer, 1, transferred) == V::Result::DeviceFailed && !transferred;
            passed = passed && V::read_at(old_file, 0, buffer, 0, transferred) == V::Result::DeviceFailed && !transferred;
            passed = passed && V::read(empty_file, buffer, 1, transferred) == V::Result::DeviceFailed && !transferred;
            passed = passed && V::seek(old_file, 0) == V::Result::DeviceFailed;
            passed = passed && V::stat(path, node) == V::Result::DeviceFailed;
            passed = passed && V::list(path, 0, node, present) == V::Result::DeviceFailed && !present;
            passed = passed && verify_data(0, 0);
            const auto invalidated = V::cache_statistics();
            passed = passed && invalidated.resident_pages == baseline_cache.resident_pages &&
                     invalidated.invalidations > baseline_cache.invalidations;
            M::refresh();
            passed = passed && M::inspect(old_volume, info) && info.state == M::State::Failed &&
                     info.generation == generation && info.open_files == 2;
            M::VolumeId rejected = M::InvalidVolume;
            passed = passed && M::mount_fat32(device, 1, path, rejected) == V::Result::Busy && !rejected;
            passed = passed && M::unmount(old_volume) == V::Result::Busy;
        }
        // Cleanup must execute even when an assertion fails. Do not dispatch
        // userspace while a temporary disk filesystem remains mounted.
        if (old_file && V::close(old_file) != V::Result::Ok) passed = false;
        if (empty_file && V::close(empty_file) != V::Result::Ok) passed = false;
        if (old_volume && M::unmount(old_volume) != V::Result::Ok) passed = false;
        if (M::count() != baseline_volumes || V::mount_count() != baseline_mounts) {
            log("[FAT32-PROBE] UNSAFE MOUNT RETAINED; HALTING\r\n");
            for (;;) asm volatile("cli; hlt");
        }
        if (!passed) return false;
        if (M::inspect(old_volume, info) || M::unmount(old_volume) != V::Result::InvalidHandle) return false;
        if (V::read(old_file, buffer, 1, transferred) != V::Result::InvalidHandle) return false;
        M::VolumeId fresh_volume = M::InvalidVolume;
        if (M::mount_fat32(device, 1, path, fresh_volume) != V::Result::Ok) return false;
        const auto fresh_cache_before = V::cache_statistics();
        reset_buffer();
        passed = fresh_volume != old_volume && M::inspect(fresh_volume, info) &&
                 info.state == M::State::Mounted && info.generation != generation &&
                 V::read_path(file, 0, buffer, 1300, transferred) == V::Result::Ok &&
                 transferred == 1300 && verify_data(0, 1300);
        const auto fresh_cache_after = V::cache_statistics();
        passed = passed && fresh_cache_after.fills == fresh_cache_before.fills + 1 &&
                 fresh_cache_after.misses == fresh_cache_before.misses + 1;
        if (M::unmount(fresh_volume) != V::Result::Ok) passed = false;
        passed = passed && V::cache_statistics().resident_pages == baseline_cache.resident_pages;
        if (passed) log("[FAT32-PROBE] PAGE CACHE GENERATION AND REMOUNT ISOLATION PASS\r\n");
        if (M::count() != baseline_volumes || V::mount_count() != baseline_mounts) {
            log("[FAT32-PROBE] UNSAFE MOUNT RETAINED; HALTING\r\n");
            for (;;) asm volatile("cli; hlt");
        }
        const auto restored = Memory::PhysicalMemory::stats();
        if (!passed || BlockDevice::count() != baseline_devices ||
            restored.allocated_pages != baseline_memory.allocated_pages ||
            restored.free_pages != baseline_memory.free_pages) return false;
        log("[FAT32-PROBE] MANAGED STOP REBIND CYCLE PASS\r\n");
    }
    V::NodeInfo original{};
    if (V::stat("/Documents/LICENSE.TXT", original) != V::Result::Ok || original.directory) return false;
    log("[FAT32-PROBE] STALE MEDIA AND HANDLE ISOLATION PASS\r\n");
    log("[FAT32-PROBE] STORAGE MANAGER AND DMA RECLAMATION PASS\r\n");
    log("[FAT32-PROBE] UNMOUNT AND EMBEDDED ROOT RESTORATION PASS\r\n");
    return true;
}

bool test(Mode mode) {
    const auto id = VirtioBlk::device_id();
    DeviceInfo device{};
    if (!id || !BlockDevice::inspect(id, device) || !device.online ||
        !device.geometry.read_only || device.geometry.sector_count != DiskSectors) return false;
    Result io = Result::Ok;
    if (P::scan(id, table, io) != P::ScanResult::Ok || io != Result::Ok ||
        table.count != 1 || table.entries[0].index != 1 ||
        table.entries[0].first_lba != PartitionStart ||
        table.entries[0].sector_count != PartitionSectors) return false;
    if (mode == Mode::Lifecycle) return verify_managed_lifecycle(id);
    const auto initialized = F::initialize(volume, table, 1);
    if (mode == Mode::InvalidBpb) {
        if (initialized != V::Result::IoError || volume.ready || volume.mount_id) return false;
        log("[FAT32-PROBE] INVALID BPB REJECTED PASS\r\n");
        return true;
    }
    if (initialized != V::Result::Ok) return false;
    const uint32_t before = V::mount_count();
    // Temporarily cover an existing directory only while the kernel owns
    // execution. No user process may dispatch until unmount completes.
    if (F::mount(volume, "/Documents") != V::Result::Ok) return false;
    const bool passed = verify_volume(mode);
    if (F::unmount(volume) != V::Result::Ok) {
        log("[FAT32-PROBE] UNSAFE MOUNT RETAINED; HALTING\r\n");
        for (;;) asm volatile("cli; hlt");
    }
    V::NodeInfo original{};
    if (V::mount_count() != before ||
        V::stat("/Documents/LICENSE.TXT", original) != V::Result::Ok || original.directory) return false;
    log("[FAT32-PROBE] UNMOUNT AND EMBEDDED ROOT RESTORATION PASS\r\n");
    return passed;
}

}

void run() {
    const auto mode = requested();
    if (mode == Mode::Off) return;
    if (mode == Mode::Invalid) {
        log("[FAT32-PROBE] POLICY REJECTED\r\n");
        return;
    }
    log("[FAT32-PROBE] START READ ONLY DIAGNOSTIC\r\n");
    const bool passed = test(mode);
    table = {};
    log(passed ? "[FAT32-PROBE] PASS\r\n" : "[FAT32-PROBE] FAIL\r\n");
}

}
