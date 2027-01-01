#ifndef YUANXIANGOS_PAGING64_H
#define YUANXIANGOS_PAGING64_H

#include <stdint.h>

namespace YuanxiangOS {
namespace Memory {
namespace Paging64 {

constexpr uint64_t Present = 1ULL << 0;
constexpr uint64_t Writable = 1ULL << 1;
constexpr uint64_t User = 1ULL << 2;
constexpr uint64_t WriteThrough = 1ULL << 3;
constexpr uint64_t CacheDisable = 1ULL << 4;
constexpr uint64_t LargePage = 1ULL << 7;
constexpr uint64_t NoExecute = 1ULL << 63;
constexpr uint64_t AddressMask = 0x000FFFFFFFFFF000ULL;
constexpr uintptr_t PhysicalLimit = 0x100000000ULL;
constexpr uintptr_t UserStart = 0x0000008000000000ULL;
constexpr uintptr_t UserEnd = UserStart + 0x80000000ULL;
constexpr uint32_t Entries = 512;
constexpr uint32_t ShiftL4 = 39;
constexpr uint32_t ShiftL3 = 30;
constexpr uint32_t ShiftL2 = 21;
constexpr uint32_t ShiftL1 = 12;
constexpr uint32_t UserSlot = (UserStart >> ShiftL4) & 511u;
constexpr uintptr_t DeviceWindowStart = 0x0000010000000000ULL;
constexpr uintptr_t DeviceWindowBytes = 16ULL * 1024 * 1024;
constexpr uintptr_t DeviceWindowEnd = DeviceWindowStart + DeviceWindowBytes;
constexpr uint32_t DeviceSlot = (DeviceWindowStart >> ShiftL4) & 511u;

constexpr uint32_t index(uintptr_t address, uint32_t shift) {
    return static_cast<uint32_t>((address >> shift) & 511u);
}

constexpr bool canonical(uintptr_t address) {
    return (address >> 47) == 0 || (address >> 47) == 0x1FFFFULL;
}

constexpr bool user_address(uintptr_t address) {
    return address >= UserStart && address < UserEnd;
}

constexpr bool aligned(uintptr_t address) {
    return (address & 4095u) == 0;
}

static_assert(sizeof(uintptr_t) == 8, "Native x86-64 paging requires 64-bit addresses");
static_assert(Entries * sizeof(uint64_t) == 4096, "Page-table size");
static_assert(UserSlot == 1, "Private user PML4 slot");
static_assert(DeviceSlot == 2, "Independent supervisor device PML4 slot");
static_assert(index(DeviceWindowEnd - 1, ShiftL4) == DeviceSlot, "Device window must fit one PML4 slot");
static_assert(canonical(DeviceWindowStart) && canonical(DeviceWindowEnd - 1), "Canonical device window");
static_assert(DeviceWindowStart >= UserEnd, "Device window must not overlap userspace");
static_assert(index(UserEnd - 1, ShiftL4) == UserSlot, "User window must fit one PML4 slot");
static_assert(UserStart >= PhysicalLimit, "User virtual addresses must not overlap low physical mappings");
static_assert(canonical(UserStart) && canonical(UserEnd - 1), "Canonical user window");

}
}
}

#endif
