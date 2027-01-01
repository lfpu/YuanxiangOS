#include "../../kernel/services/update_storage_boot_policy.h"
#include <cassert>
#include <cstdio>

namespace P = YuanxiangOS::Services::Update::StorageBootPolicy;
using P::Mode;

int main() {
    assert(P::parse(nullptr) == Mode::Off);
    assert(P::parse("") == Mode::Off);
    assert(P::parse("yuanxiangos.mode=headless") == Mode::Off);
    assert(!P::permits_write(Mode::Off));
    assert(!P::permits_write(Mode::Invalid));
    std::puts("PASS 1: default disabled");
    assert(P::parse("yuanxiangos.update_storage=initialize") == Mode::Initialize);
    assert(P::parse("yuanxiangos.update_storage=install") == Mode::Install);
    assert(P::parse("yuanxiangos.update_storage=trial") == Mode::Trial);
    assert(P::parse("yuanxiangos.update_storage=confirm") == Mode::Confirm);
    assert(P::parse("yuanxiangos.update_storage=rollback") == Mode::Rollback);
    assert(P::parse("yuanxiangos.update_storage=verify") == Mode::Verify);
    assert(!P::permits_write(Mode::Verify));
    assert(P::permits_write(Mode::Initialize));
    assert(P::permits_write(Mode::Install));
    assert(P::permits_write(Mode::Trial));
    assert(P::permits_write(Mode::Confirm));
    assert(P::permits_write(Mode::Rollback));
    std::puts("PASS 2: exact operation authorization and read-only verification");
    assert(P::parse("yuanxiangos.update_storage") == Mode::Invalid);
    assert(P::parse("yuanxiangos.update_storage=1") == Mode::Invalid);
    assert(P::parse("yuanxiangos.update_storage=install-extra") == Mode::Invalid);
    assert(P::parse("yuanxiangos.update_storage=install yuanxiangos.update_storage=install") == Mode::Invalid);
    assert(P::parse("yuanxiangos.update_storage=install yuanxiangos.update_storage=verify") == Mode::Invalid);
    std::puts("PASS 3: malformed and duplicate authorization rejected");
    assert(P::parse("yuanxiangos.update_storage=install yuanxiangos.block_write=fixture") == Mode::Invalid);
    assert(P::parse("yuanxiangos.persistent_probe=initialize yuanxiangos.update_storage=install") == Mode::Invalid);
    assert(P::parse("yuanxiangos.block_probe=1 yuanxiangos.update_storage=trial") == Mode::Invalid);
    assert(P::parse("yuanxiangos.storage_removal=1 yuanxiangos.update_storage=verify") == Mode::Invalid);
    assert(P::parse("yuanxiangos.block_write=fixture") == Mode::Invalid);
    std::puts("PASS 4: legacy fixture conflict rejection");
    assert(P::parse("yuanxiangos.mode=headless\tyuanxiangos.update_storage=install\r\n") == Mode::Install);
    assert(P::parse("other=yuanxiangos.update_storage=install") == Mode::Off);
    std::puts("PASS 5: whole-token matching and whitespace handling");
    std::puts("Update storage boot policy: PASS 5/5");
}
