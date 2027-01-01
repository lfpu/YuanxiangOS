#include "../../kernel/memory/tlb_leaf_transition.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace YuanxiangOS::Memory;
using namespace YuanxiangOS::Memory::Smp;
using namespace YuanxiangOS::Memory::Paging64;

int main() {
    constexpr uintptr_t a = 0x200000;
    constexpr uintptr_t b = 0x300000;
    constexpr uint64_t permissions = Present | Writable | User | NoExecute;
    uint64_t result = 0;
    assert(encode_leaf_replacement(a | permissions | Accessed | Dirty, a, b, result));
    assert(result == (b | permissions));
    assert(encode_leaf_replacement(a | Present | User, a, b, result));
    assert(result == (b | Present | User));
    std::puts("[PASS] Leaf replacement preserves permissions and clears old A/D bits");

    const uint64_t previous = result;
    assert(!encode_leaf_replacement(a | permissions, a, a, result));
    assert(!encode_leaf_replacement(a | permissions, b, a, result));
    assert(!encode_leaf_replacement(a | permissions, a, 0, result));
    assert(!encode_leaf_replacement(a | permissions, a, b + 1, result));
    assert(!encode_leaf_replacement(a | permissions, a, 0x70000, result));
    assert(!encode_leaf_replacement(a | permissions, a, PhysicalLimit, result));
    assert(!encode_leaf_replacement(a | Writable | User, a, b, result));
    assert(!encode_leaf_replacement(a | Present | Writable, a, b, result));
    for (uint64_t flag : std::initializer_list<uint64_t>{Global, LargePage, CacheDisable, WriteThrough, 1ULL << 9, 1ULL << 52}) {
        assert(!encode_leaf_replacement(a | permissions | flag, a, b, result));
    }
    assert(result == previous);
    std::puts("[PASS] Invalid frames, absent/private permissions, Global and unexpected flags rejected");

    assert(valid_test_address(UserStart));
    assert(valid_test_address(UserEnd - 4096));
    assert(!valid_test_address(UserStart - 4096));
    assert(!valid_test_address(UserEnd));
    assert(!valid_test_address(UserStart + 1));
    assert(!valid_test_address(DeviceWindowStart));
    std::puts("[PASS] Restricted aligned private virtual address range");

    alignas(8) uint64_t entry = a | permissions | Accessed | Dirty;
    assert(replace_leaf(&entry, a | permissions, a, b));
    assert(entry == (b | permissions));
    assert(!replace_leaf(&entry, a | permissions, a, b));
    assert(!replace_leaf(&entry, b | Present | User, b, a));
    assert(!replace_leaf(nullptr, b | permissions, b, a));
    assert(entry == (b | permissions));
    entry |= Accessed;
    assert(replace_leaf(&entry, b | permissions | Dirty, b, a));
    assert(entry == (a | permissions));
    std::puts("[PASS] Atomic leaf transition handles A/D changes and rejects stale frame or permissions");
    std::puts("[PASS] TLB leaf transition host acceptance 4/4");
}
