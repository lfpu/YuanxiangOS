#include "../../kernel/services/update_execution_boot_policy.h"
#include <cassert>
#include <cstdio>

namespace E = GraphOS::Services::Update::ExecutionBootPolicy;
namespace S = GraphOS::Services::Update::StorageBootPolicy;

int main() {
    assert(E::parse(nullptr) == E::Mode::Off);
    assert(E::parse("graphos.mode=headless") == E::Mode::Off);
    assert(E::parse("graphos.update_execution=initialize") == E::Mode::Initialize);
    assert(E::parse("graphos.update_execution=install") == E::Mode::Install);
    assert(E::parse("graphos.update_execution=trial") == E::Mode::Trial);
    assert(E::parse("graphos.update_execution=confirm") == E::Mode::Confirm);
    assert(E::parse("graphos.update_execution=fallback") == E::Mode::Fallback);
    assert(E::parse("graphos.update_execution=recover") == E::Mode::Recover);
    assert(E::parse("graphos.update_execution=verify") == E::Mode::Verify);
    assert(E::storage_mode(E::Mode::Confirm) == S::Mode::Trial);
    assert(!S::permits_write(E::storage_mode(E::Mode::Recover)));
    assert(!S::permits_write(E::storage_mode(E::Mode::Verify)));
    assert(E::parse("graphos.update_execution=unknown") == E::Mode::Invalid);
    assert(E::parse("graphos.update_execution=confirm graphos.update_execution=confirm") == E::Mode::Invalid);
    assert(E::parse("graphos.update_execution=install graphos.update_storage=install") == E::Mode::Invalid);
    assert(E::parse("graphos.block_write=fixture graphos.update_execution=install") == E::Mode::Invalid);
    assert(E::parse("graphos.update_execution=recover graphos.serial_management=local") == E::Mode::Invalid);
    assert(E::parse("graphos.update_execution=verify graphos.persistent_probe=verify") == E::Mode::Invalid);
    assert(E::parse("graphos.update_execution=trial\tgraphos.mode=headless") == E::Mode::Trial);
    std::puts("Update executable boot authorization: PASS");
}
