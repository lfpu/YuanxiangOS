#include "partition_probe.h"
#include "partition_table.h"
#include "virtio_blk.h"
#include "../boot/boot_info.h"
#include "../services/serial_management_policy.h"
#include "../port.h"

namespace YuanxiangOS::Storage::PartitionProbe {
namespace {
namespace P = PartitionTable;
namespace Policy = Services::SerialPolicy;
constexpr uint64_t FixtureSectors = 8192;
P::Table table{};
uint8_t buffer[SectorBytes * 2]{};

enum class Mode { Off, Mbr, Gpt, InvalidGpt, Invalid };

Mode requested() {
    const auto* info = Boot::info();
    if (!info || !(info->flags & (1u << 2)) || !info->cmdline) return Mode::Off;
    const char* cursor = reinterpret_cast<const char*>(static_cast<uintptr_t>(info->cmdline));
    Mode mode = Mode::Off;
    bool seen = false;
    while (*cursor) {
        while (Policy::whitespace(*cursor)) ++cursor;
        const char* begin = cursor;
        while (*cursor && !Policy::whitespace(*cursor)) ++cursor;
        if (!Policy::prefix(begin, cursor, "yuanxiangos.partition_probe")) continue;
        if (seen) return Mode::Invalid;
        seen = true;
        if (Policy::equals(begin, cursor, "yuanxiangos.partition_probe=mbr")) mode = Mode::Mbr;
        else if (Policy::equals(begin, cursor, "yuanxiangos.partition_probe=gpt")) mode = Mode::Gpt;
        else if (Policy::equals(begin, cursor, "yuanxiangos.partition_probe=invalid-gpt")) mode = Mode::InvalidGpt;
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

bool verify_sector(uint32_t index, uint64_t relative_lba, uint8_t expected) {
    for (auto& byte : buffer) byte = 0xcc;
    if (P::read(table, index, relative_lba, 1, buffer, sizeof(buffer)) != Result::Ok) return false;
    for (uint32_t i = 0; i < SectorBytes; ++i)
        if (buffer[i] != expected) return false;
    for (uint32_t i = SectorBytes; i < sizeof(buffer); ++i)
        if (buffer[i] != 0xcc) return false;
    return true;
}

bool test(Mode mode) {
    const DeviceId id = VirtioBlk::device_id();
    DeviceInfo info{};
    if (!id || !VirtioBlk::ready() || !BlockDevice::inspect(id, info) ||
        !info.online || !info.geometry.read_only ||
        info.geometry.sector_count != FixtureSectors ||
        info.geometry.sector_bytes != SectorBytes) return false;
    Result io = Result::Ok;
    const auto result = P::scan(id, table, io);
    if (mode == Mode::InvalidGpt) {
        if (result != P::ScanResult::InvalidTable || io != Result::Ok ||
            table.count != 0 || table.device != InvalidDevice ||
            table.scheme != P::Scheme::None) return false;
        log("[PARTITION-PROBE] INVALID GPT REJECTED WITHOUT PARTIAL TABLE\r\n");
        return true;
    }
    if (result != P::ScanResult::Ok || io != Result::Ok ||
        table.device != id || table.disk_sectors != FixtureSectors || table.count != 2) return false;
    const auto& first = table.entries[0];
    const auto& second = table.entries[1];
    if (first.index != 1 || first.first_lba != 2048 || first.sector_count != 1024 ||
        second.first_lba != 4096 || second.sector_count != 2048) return false;
    if (mode == Mode::Mbr) {
        if (table.scheme != P::Scheme::Mbr || first.mbr_type != 0x83 ||
            !first.bootable || second.index != 3 || second.mbr_type != 0x0c) return false;
        log("[PARTITION-PROBE] MBR PRIMARY TABLE PASS\r\n");
    } else {
        if (table.scheme != P::Scheme::Gpt || second.index != 128 ||
            first.unique_guid[0] != 1 || second.unique_guid[0] != 2 ||
            first.attributes != 4) return false;
        log("[PARTITION-PROBE] GPT PRIMARY BACKUP AND CRC PASS\r\n");
    }
    if (!verify_sector(first.index, 0, 0xa1) ||
        !verify_sector(first.index, first.sector_count - 1, 0xb2) ||
        !verify_sector(second.index, 0, 0xc3) ||
        !verify_sector(second.index, second.sector_count - 1, 0xd4)) return false;
    log("[PARTITION-PROBE] RELATIVE FIRST LAST SECTOR DATA PASS\r\n");
    for (auto& byte : buffer) byte = 0xcc;
    if (P::read(table, first.index, first.sector_count, 1, buffer, sizeof(buffer)) != Result::OutOfRange ||
        P::read(table, first.index, first.sector_count - 1, 2, buffer, sizeof(buffer)) != Result::OutOfRange ||
        P::read(table, first.index, UINT64_MAX, 1, buffer, sizeof(buffer)) != Result::OutOfRange ||
        P::read(table, 2, 0, 1, buffer, sizeof(buffer)) != Result::InvalidArgument) return false;
    for (auto byte : buffer) if (byte != 0xcc) return false;
    log("[PARTITION-PROBE] CROSS PARTITION READ REJECTED PASS\r\n");
    return true;
}
}

void run() {
    const Mode mode = requested();
    if (mode == Mode::Off) return;
    if (mode == Mode::Invalid) {
        log("[PARTITION-PROBE] POLICY REJECTED\r\n");
        return;
    }
    log("[PARTITION-PROBE] START READ ONLY DIAGNOSTIC\r\n");
    const bool passed = test(mode);
    table = {};
    log(passed ? "[PARTITION-PROBE] PASS\r\n" : "[PARTITION-PROBE] FAIL\r\n");
}

}
