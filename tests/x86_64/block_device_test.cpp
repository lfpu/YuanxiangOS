#include "../../kernel/storage/block_device.h"
#include <assert.h>
#include <stdint.h>

using namespace YuanxiangOS::Storage;
namespace B = YuanxiangOS::Storage::BlockDevice;

struct FakeDisk {
    bool online = true;
    unsigned reads = 0;
    unsigned writes = 0;
    unsigned flushes = 0;
    Result response = Result::Ok;
};

static bool ready(void* context) { return static_cast<FakeDisk*>(context)->online; }
static Result read(void* context, uint64_t lba, uint32_t sectors, void* destination) {
    auto& disk = *static_cast<FakeDisk*>(context);
    ++disk.reads;
    if (disk.response != Result::Ok) return disk.response;
    auto* output = static_cast<uint8_t*>(destination);
    for (uint32_t i = 0; i < sectors * SectorBytes; ++i) output[i] = uint8_t(lba + i);
    return Result::Ok;
}
static Result write(void* context, uint64_t, uint32_t, const void*) {
    auto& disk = *static_cast<FakeDisk*>(context);
    ++disk.writes;
    return disk.response;
}
static Result flush(void* context) {
    auto& disk = *static_cast<FakeDisk*>(context);
    ++disk.flushes;
    return disk.response;
}

int main() {
    FakeDisk disk;
    const Operations ops{ready, read, write, flush};
    const Geometry geometry{128, SectorBytes, 8, false, true};
    uint8_t buffer[4096]{};
    assert(B::count() == 0);
    assert(B::read(0, 0, 1, buffer, sizeof(buffer)) == Result::NoDevice);
    assert(B::register_device(nullptr, geometry, ops, &disk) == InvalidDevice);
    assert(B::register_device("bad", {0, 512, 8, false, true}, ops, &disk) == InvalidDevice);
    assert(B::register_device("bad", {128, 4096, 8, false, true}, ops, &disk) == InvalidDevice);
    const auto id = B::register_device("fake0", geometry, ops, &disk);
    assert(id != InvalidDevice);
    assert(B::register_device("fake0", geometry, ops, &disk) == InvalidDevice);
    assert(B::count() == 1);
    DeviceInfo info{};
    assert(B::enumerate(0, info) && info.id == id && info.online && info.geometry.sector_count == 128);
    assert(!B::enumerate(1, info));
    assert(B::read(id, 0, 0, buffer, sizeof(buffer)) == Result::InvalidArgument);
    assert(B::read(id, 0, 1, nullptr, sizeof(buffer)) == Result::InvalidArgument);
    assert(B::read(id, 0, 1, buffer, 511) == Result::InvalidArgument);
    assert(B::read(id, 0, 9, buffer, sizeof(buffer)) == Result::InvalidArgument);
    assert(B::read(id, 128, 1, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(B::read(id, 127, 2, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(B::read(id, UINT64_MAX, 2, buffer, sizeof(buffer)) == Result::OutOfRange);
    assert(disk.reads == 0);
    assert(B::read(id, 0, 8, buffer, sizeof(buffer)) == Result::Ok);
    for (unsigned i = 0; i < sizeof(buffer); ++i) assert(buffer[i] == uint8_t(i));
    assert(B::read(id, 127, 1, buffer, sizeof(buffer)) == Result::Ok);
    assert(buffer[0] == 127 && disk.reads == 2);
    assert(B::write(id, 0, 1, buffer, sizeof(buffer)) == Result::Ok && disk.writes == 1);
    assert(B::flush(id) == Result::Ok && disk.flushes == 1);
    disk.response = Result::IoError;
    assert(B::read(id, 0, 1, buffer, sizeof(buffer)) == Result::IoError);
    disk.response = Result::Timeout;
    assert(B::write(id, 0, 1, buffer, sizeof(buffer)) == Result::Timeout);
    disk.online = false;
    assert(B::inspect(id, info) && !info.online);
    assert(B::read(id, 0, 1, buffer, sizeof(buffer)) == Result::DeviceFailed);
    FakeDisk readonly_disk;
    const auto ro = B::register_device("readonly0", {128, 512, 8, true, false}, {ready, read, nullptr, nullptr}, &readonly_disk);
    assert(ro != InvalidDevice);
    assert(B::write(ro, 0, 1, buffer, sizeof(buffer)) == Result::ReadOnly);
    assert(B::flush(ro) == Result::ReadOnly);
    assert(readonly_disk.writes == 0 && readonly_disk.flushes == 0);
    assert(B::read(ro, 0, 1, buffer, sizeof(buffer)) == Result::Ok);
    // Explicit lifecycle operations preserve the original ID and geometry.
    FakeDisk wrong_owner;
    assert(!B::detach(id, ops, &wrong_owner));
    assert(!B::detach(InvalidDevice, ops, &disk));
    assert(B::inspect(id, info));
    const auto original_generation = info.generation;
    assert(original_generation != InvalidGeneration);
    assert(B::detach(id, ops, &disk));
    assert(B::inspect(id, info));
    const auto detached_generation = info.generation;
    assert(detached_generation != original_generation);
    assert(!B::media_current(id, original_generation));
    assert(!B::media_current(id, detached_generation));
    assert(B::detach(id, ops, &disk));
    assert(B::inspect(id, info) && info.generation == detached_generation);
    disk.online = true;
    disk.response = Result::Ok;
    const auto previous_reads = disk.reads;
    const auto previous_writes = disk.writes;
    const auto previous_flushes = disk.flushes;
    assert(B::inspect(id, info) && !info.online && info.id == id);
    assert(B::read(id, 0, 1, buffer, sizeof(buffer)) == Result::DeviceFailed);
    assert(B::write(id, 0, 1, buffer, sizeof(buffer)) == Result::DeviceFailed);
    assert(B::flush(id) == Result::DeviceFailed);
    assert(disk.reads == previous_reads && disk.writes == previous_writes && disk.flushes == previous_flushes);
    assert(!B::reattach(id, geometry, ops, &wrong_owner));
    assert(!B::reattach(id, {256, 512, 8, false, true}, ops, &disk));
    assert(!B::reattach(id, {128, 512, 8, true, true}, ops, &disk));
    disk.online = false;
    assert(!B::reattach(id, geometry, ops, &disk));
    disk.online = true;
    assert(B::reattach(id, geometry, ops, &disk));
    assert(B::media_current(id, detached_generation));
    assert(!B::media_current(id, original_generation));
    assert(!B::media_current(id, InvalidGeneration));
    assert(!B::reattach(id, geometry, ops, &disk));
    assert(B::inspect(id, info) && info.generation == detached_generation);
    for (unsigned cycle = 0; cycle < 32; ++cycle) {
        const auto previous_generation = info.generation;
        assert(B::detach(id, ops, &disk));
        assert(B::reattach(id, geometry, ops, &disk));
        assert(B::inspect(id, info) && info.online);
        assert(info.generation > previous_generation);
        assert(!B::media_current(id, previous_generation));
        assert(B::media_current(id, info.generation));
    }
    assert(B::count() == 2);
    assert(B::inspect(id, info) && info.online && info.id == id);
    assert(B::read(id, 127, 1, buffer, sizeof(buffer)) == Result::Ok);
    assert(buffer[0] == 127);
    assert(B::register_device("fake0", geometry, ops, &disk) == InvalidDevice);
    // Exercise fixed registry capacity and stable IDs.
    char name[] = "disk00";
    while (B::count() < MaxBlockDevices) {
        const auto index = B::count();
        name[4] = char('0' + index / 10);
        name[5] = char('0' + index % 10);
        assert(B::register_device(name, geometry, ops, &disk) == index + 1);
    }
    assert(B::register_device("overflow", geometry, ops, &disk) == InvalidDevice);
    assert(B::inspect(id, info) && info.id == id);
    return 0;
}
