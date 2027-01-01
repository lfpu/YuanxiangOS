#ifndef YUANXIANGOS_BLOCK_WRITE_PROBE_H
#define YUANXIANGOS_BLOCK_WRITE_PROBE_H

#if defined(YUANXIANGOS_BLOCK_WRITE_FIXTURE)
#include "block_device.h"
#include "block_write_policy.h"
#include "virtio_blk.h"
#include "../port.h"

namespace YuanxiangOS::Storage::BlockWriteProbe {
namespace {

uint8_t write_data[MaxTransferSectors * SectorBytes];
uint8_t read_data[MaxTransferSectors * SectorBytes];

void log(const char* text) {
    while (*text) {
        unsigned spin = 0;
        while (!(inb(0x3fd) & 0x20u) && spin < 10000u) ++spin;
        if (spin == 10000u) return;
        outb(0x3f8, static_cast<uint8_t>(*text++));
    }
}

constexpr uint8_t pattern(uint64_t sector, uint32_t offset) {
    return static_cast<uint8_t>(sector * 31u + offset * 17u + (offset >> 4u) * 11u + 0xd3u);
}

void fill_pattern(uint64_t lba, uint32_t count) {
    for (uint32_t i = 0; i < count * SectorBytes; ++i)
        write_data[i] = pattern(lba + i / SectorBytes, i % SectorBytes);
}

bool verify(DeviceId id, uint64_t lba, uint32_t count) {
    for (auto& byte : read_data) byte = 0xcc;
    if (BlockDevice::read(id, lba, count, read_data, sizeof(read_data)) != Result::Ok) return false;
    for (uint32_t i = 0; i < count * SectorBytes; ++i)
        if (read_data[i] != pattern(lba + i / SectorBytes, i % SectorBytes)) return false;
    for (uint32_t i = count * SectorBytes; i < sizeof(read_data); ++i)
        if (read_data[i] != 0xcc) return false;
    return true;
}

bool signature_valid(DeviceId id) {
    return BlockDevice::read(id, WritePolicy::SignatureSector, 1, read_data, sizeof(read_data)) == Result::Ok &&
           WritePolicy::valid_signature(read_data, SectorBytes);
}

bool test(DeviceId id, const DeviceInfo& info) {
    namespace W = WritePolicy;
    constexpr uint64_t first = W::FirstWritableSector;
    constexpr uint64_t last = first + W::WritableSectors - 1;
    if (info.geometry.read_only) {
        return BlockDevice::write(id, first, 1, write_data, sizeof(write_data)) == Result::ReadOnly &&
               BlockDevice::flush(id) == Result::ReadOnly;
    }
    if (!info.geometry.flush_supported || info.geometry.sector_count != W::FixtureSectors ||
        !signature_valid(id)) return false;
    if (BlockDevice::write(id, first - 1, 1, write_data, sizeof(write_data)) != Result::OutOfRange ||
        BlockDevice::write(id, last, 2, write_data, sizeof(write_data)) != Result::OutOfRange ||
        BlockDevice::write(id, W::SignatureSector, 1, write_data, sizeof(write_data)) != Result::OutOfRange ||
        BlockDevice::write(id, UINT64_MAX, 1, write_data, sizeof(write_data)) != Result::OutOfRange ||
        BlockDevice::write(id, first, 0, write_data, sizeof(write_data)) != Result::InvalidArgument ||
        BlockDevice::write(id, first, 9, write_data, sizeof(write_data)) != Result::InvalidArgument ||
        BlockDevice::write(id, first, 1, write_data, SectorBytes - 1) != Result::InvalidArgument ||
        BlockDevice::write(id, first, 1, nullptr, sizeof(write_data)) != Result::InvalidArgument) return false;
    log("[BLOCK-WRITE-FIXTURE] WRITE BOUNDS PASS\r\n");

    // A second boot must observe the previous flushed data before writing.
    if (verify(id, first, 1) && verify(id, first + 8, 8) && verify(id, last, 1)) {
        log("[BLOCK-WRITE-FIXTURE] PREVIOUS BOOT DATA PASS\r\n");
        return signature_valid(id);
    }
    fill_pattern(first, 1);
    if (BlockDevice::write(id, first, 1, write_data, sizeof(write_data)) != Result::Ok) return false;
    fill_pattern(first + 8, 8);
    if (BlockDevice::write(id, first + 8, 8, write_data, sizeof(write_data)) != Result::Ok) return false;
    fill_pattern(last, 1);
    if (BlockDevice::write(id, last, 1, write_data, sizeof(write_data)) != Result::Ok) return false;
    if (BlockDevice::flush(id) != Result::Ok) return false;
    if (!verify(id, first, 1) || !verify(id, first + 8, 8) || !verify(id, last, 1)) return false;
    log("[BLOCK-WRITE-FIXTURE] WRITE AND FLUSH PASS\r\n");
    if (!VirtioBlk::stop() || !VirtioBlk::initialize() || VirtioBlk::device_id() != id) return false;
    DeviceInfo restored{};
    if (!BlockDevice::inspect(id, restored) || !restored.online || restored.geometry.read_only ||
        !restored.geometry.flush_supported) return false;
    if (!verify(id, first, 1) || !verify(id, first + 8, 8) || !verify(id, last, 1) ||
        !signature_valid(id)) return false;
    log("[BLOCK-WRITE-FIXTURE] RESET REATTACH DATA PASS\r\n");
    return true;
}

}

inline void run() {
    const auto id = VirtioBlk::device_id();
    DeviceInfo info{};
    if (!id || !BlockDevice::inspect(id, info) || !info.online) {
        log("[BLOCK-WRITE-FIXTURE] NO ONLINE DEVICE\r\n");
        return;
    }
    if (!test(id, info)) {
        log("[BLOCK-WRITE-FIXTURE] TEST FAILED\r\n");
        return;
    }
    log(info.geometry.read_only ? "[BLOCK-WRITE-FIXTURE] READ ONLY REJECTION PASS\r\n" :
                                  "[BLOCK-WRITE-FIXTURE] TEST PASS\r\n");
}

}
#endif
#endif
