#include "../../kernel/services/update_execution_boot_policy.h"
#include <cassert>
#include <cstdio>

namespace E = YuanxiangOS::Services::Update::ExecutionBootPolicy;
namespace S = YuanxiangOS::Services::Update::StorageBootPolicy;

int main() {
    assert(E::parse(nullptr) == E::Mode::Off);
    assert(E::parse("yuanxiangos.mode=headless") == E::Mode::Off);
    assert(E::parse("yuanxiangos.update_execution=initialize") == E::Mode::Initialize);
    assert(E::parse("yuanxiangos.update_execution=install") == E::Mode::Install);
    assert(E::parse("yuanxiangos.update_execution=trial") == E::Mode::Trial);
    assert(E::parse("yuanxiangos.update_execution=confirm") == E::Mode::Confirm);
    assert(E::parse("yuanxiangos.update_execution=fallback") == E::Mode::Fallback);
    assert(E::parse("yuanxiangos.update_execution=recover") == E::Mode::Recover);
    assert(E::parse("yuanxiangos.update_execution=verify") == E::Mode::Verify);
    assert(E::storage_mode(E::Mode::Confirm) == S::Mode::Trial);
    assert(!S::permits_write(E::storage_mode(E::Mode::Recover)));
    assert(!S::permits_write(E::storage_mode(E::Mode::Verify)));
    assert(E::parse("yuanxiangos.update_execution=unknown") == E::Mode::Invalid);
    assert(E::parse("yuanxiangos.update_execution=confirm yuanxiangos.update_execution=confirm") == E::Mode::Invalid);
    assert(E::parse("yuanxiangos.update_execution=install yuanxiangos.update_storage=install") == E::Mode::Invalid);
    assert(E::parse("yuanxiangos.block_write=fixture yuanxiangos.update_execution=install") == E::Mode::Invalid);
    assert(E::parse("yuanxiangos.update_execution=recover yuanxiangos.serial_management=local") == E::Mode::Invalid);
    assert(E::parse("yuanxiangos.update_execution=verify yuanxiangos.persistent_probe=verify") == E::Mode::Invalid);
    assert(E::parse("yuanxiangos.update_execution=trial\tyuanxiangos.mode=headless") == E::Mode::Trial);
    std::puts("Update executable boot authorization: PASS");
}
