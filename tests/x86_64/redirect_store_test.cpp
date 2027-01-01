#include "../../kernel/process/redirect_store.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace YuanxiangOS::Process::Redirect;

static Store store;
static uint8_t payload[MaxFileBytes];
static uint8_t output[MaxFileBytes];

int main() {
    uint32_t bytes = 0;
    assert(!valid_path("/Applications/a.xap"));
    assert(!valid_path("/tmp/../README.TXT"));
    assert(!valid_path("/tmp/"));
    assert(!valid_path("/tmp/sub/file"));
    assert(valid_path("/tmp/result.bin"));
    assert(store.begin(1, 10, "/tmp/result.bin", false) == Result::Ok);
    assert(store.write(1, 10, "abc", 3) == Result::Ok);
    assert(store.read(1, "/tmp/result.bin", 0, output, sizeof(output), bytes) == Result::NotFound);
    assert(store.commit(2, 10) == Result::PermissionDenied);
    assert(store.commit(1, 10) == Result::Ok);
    assert(store.read(2, "/tmp/result.bin", 0, output, sizeof(output), bytes) == Result::NotFound);
    assert(store.read(1, "/tmp/result.bin", 0, output, sizeof(output), bytes) == Result::Ok && bytes == 3);
    assert(!std::memcmp(output, "abc", 3));
    std::puts("[PASS] Scoped temporary paths, owner isolation and transactional publication");
    assert(store.begin(1, 11, "/tmp/result.bin", true) == Result::Ok);
    assert(store.write(1, 11, "def", 3) == Result::Ok);
    assert(store.begin(1, 12, "/tmp/result.bin", false) == Result::Busy);
    assert(store.commit(1, 11) == Result::Ok);
    assert(store.read(1, "/tmp/result.bin", 0, output, sizeof(output), bytes) == Result::Ok && bytes == 6);
    assert(!std::memcmp(output, "abcdef", 6));
    assert(store.begin(1, 12, "/tmp/result.bin", false) == Result::Ok);
    assert(store.write(1, 12, "bad", 3) == Result::Ok);
    store.abort(1, 12);
    assert(store.read(1, "/tmp/result.bin", 0, output, sizeof(output), bytes) == Result::Ok && bytes == 6);
    assert(!std::memcmp(output, "abcdef", 6));
    std::puts("[PASS] Append, concurrent-writer rejection and replacement rollback");
    for (uint32_t i = 0; i < MaxFileBytes; ++i) payload[i] = static_cast<uint8_t>(i);
    assert(store.begin(1, 13, "/tmp/result.bin", false) == Result::Ok);
    assert(store.write(1, 13, payload, sizeof(payload)) == Result::Ok);
    assert(store.write(1, 13, payload, 1) == Result::CapacityExceeded);
    store.abort(1, 13);
    assert(store.begin(1, 14, "/tmp/result.bin", false) == Result::Ok);
    assert(store.write(1, 14, payload, sizeof(payload)) == Result::Ok);
    assert(store.commit(1, 14) == Result::Ok);
    assert(store.read(1, "/tmp/result.bin", 0, output, sizeof(output), bytes) == Result::Ok && bytes == sizeof(payload));
    assert(!std::memcmp(payload, output, bytes));
    assert(store.read(1, "/tmp/result.bin", MaxFileBytes, output, 1, bytes) == Result::Ok && !bytes);
    std::puts("[PASS] Exact binary capacity, overflow rejection and EOF");
    assert(store.begin(1, 15, "/tmp/second", false) == Result::Ok);
    assert(store.begin(1, 16, "/tmp/third", false) == Result::CapacityExceeded);
    for (uint32_t owner = 2; owner <= 4; ++owner) {
        assert(store.begin(owner, 20, "/tmp/a", false) == Result::Ok);
        assert(store.begin(owner, 21, "/tmp/b", false) == Result::Ok);
    }
    assert(store.begin(5, 20, "/tmp/a", false) == Result::CapacityExceeded);
    store.release_owner(1);
    assert(!store.count(1) && store.count(2) == 2);
    assert(store.begin(5, 20, "/tmp/a", false) == Result::Ok);
    store.abort(5, 20);
    assert(!store.count(5));
    for (uint32_t owner = 2; owner <= 4; ++owner) store.release_owner(owner);
    std::puts("[PASS] Per-owner quota, global capacity and owner reclamation");
    assert(store.begin(1, 30, "/tmp/readers", false) == Result::Ok);
    assert(store.write(1, 30, "stable", 6) == Result::Ok);
    assert(store.commit(1, 30) == Result::Ok);
    assert(store.acquire_reader(2, "/tmp/readers") == Result::NotFound);
    for (uint32_t i = 0; i < 4; ++i)
        assert(store.acquire_reader(1, "/tmp/readers") == Result::Ok);
    assert(store.acquire_reader(1, "/tmp/readers") == Result::Busy);
    assert(store.begin(1, 31, "/tmp/readers", false) == Result::Busy);
    assert(store.begin(1, 31, "/tmp/readers", true) == Result::Busy);
    store.release_reader(2, "/tmp/readers");
    for (uint32_t i = 0; i < 3; ++i) store.release_reader(1, "/tmp/readers");
    assert(store.begin(1, 31, "/tmp/readers", false) == Result::Busy);
    assert(store.read(1, "/tmp/readers", 0, output, sizeof(output), bytes) == Result::Ok && bytes == 6);
    assert(!std::memcmp(output, "stable", 6));
    store.release_reader(1, "/tmp/readers");
    assert(store.begin(1, 31, "/tmp/readers", true) == Result::Ok);
    assert(store.acquire_reader(1, "/tmp/readers") == Result::Busy);
    store.abort(1, 31);
    assert(store.acquire_reader(1, "/tmp/readers") == Result::Ok);
    store.release_owner(1);
    assert(store.acquire_reader(1, "/tmp/readers") == Result::NotFound);
    assert(store.begin(1, 32, "/tmp/readers", false) == Result::Ok);
    store.abort(1, 32);
    std::puts("[PASS] Reader quota, read-write exclusion, stable contents and owner reclamation");
    std::puts("[PASS] Redirect store host acceptance 5/5");
}
