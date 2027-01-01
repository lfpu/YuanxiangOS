#include "../../kernel/platform/cpu_local_access64.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Platform::CpuLocal;

// Hosted tests intentionally exercise only the identity lookup policy.
// current_identity() may execute privileged RDMSR and is kernel-only.
int main() {
    Storage storage;
    assert(!find_published(storage, 17));
    assert(storage.slot(0)->prepare(0, 17, 0x1000));
    assert(!find_published(storage, 17));
    assert(storage.slot(0)->publish());
    assert(find_published(storage, 17) == storage.slot(0));
    assert(!find_published(storage, 18));
    assert(storage.slot(7)->prepare(7, 0x12345678, 0x1000));
    assert(storage.slot(7)->publish());
    assert(find_published(storage, 0x12345678) == storage.slot(7));
    assert(!find_published(storage, 0x78));
    assert(storage.slot(1)->prepare(1, 17, 0x1000));
    assert(find_published(storage, 17) == storage.slot(0));
    assert(storage.slot(1)->publish());
    assert(!find_published(storage, 17));
    assert(find_published(storage, 0x12345678) == storage.slot(7));
    std::puts("[PASS] Published identity lookup, sparse IDs, full-width IDs and duplicate rejection");
}
