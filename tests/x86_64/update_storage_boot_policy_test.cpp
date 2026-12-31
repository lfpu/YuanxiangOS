#include "../../kernel/services/update_storage_boot_policy.h"
#include <cassert>
#include <cstdio>

namespace P = GraphOS::Services::Update::StorageBootPolicy;
using P::Mode;

int main() {
    assert(P::parse(nullptr) == Mode::Off);
    assert(P::parse("") == Mode::Off);
    assert(P::parse("graphos.mode=headless") == Mode::Off);
    assert(!P::permits_write(Mode::Off));
    assert(!P::permits_write(Mode::Invalid));
    std::puts("PASS 1: default disabled");
    assert(P::parse("graphos.update_storage=initialize") == Mode::Initialize);
    assert(P::parse("graphos.update_storage=install") == Mode::Install);
    assert(P::parse("graphos.update_storage=trial") == Mode::Trial);
    assert(P::parse("graphos.update_storage=confirm") == Mode::Confirm);
    assert(P::parse("graphos.update_storage=rollback") == Mode::Rollback);
    assert(P::parse("graphos.update_storage=verify") == Mode::Verify);
    assert(!P::permits_write(Mode::Verify));
    assert(P::permits_write(Mode::Initialize));
    assert(P::permits_write(Mode::Install));
    assert(P::permits_write(Mode::Trial));
    assert(P::permits_write(Mode::Confirm));
    assert(P::permits_write(Mode::Rollback));
    std::puts("PASS 2: exact operation authorization and read-only verification");
    assert(P::parse("graphos.update_storage") == Mode::Invalid);
    assert(P::parse("graphos.update_storage=1") == Mode::Invalid);
    assert(P::parse("graphos.update_storage=install-extra") == Mode::Invalid);
    assert(P::parse("graphos.update_storage=install graphos.update_storage=install") == Mode::Invalid);
    assert(P::parse("graphos.update_storage=install graphos.update_storage=verify") == Mode::Invalid);
    std::puts("PASS 3: malformed and duplicate authorization rejected");
    assert(P::parse("graphos.update_storage=install graphos.block_write=fixture") == Mode::Invalid);
    assert(P::parse("graphos.persistent_probe=initialize graphos.update_storage=install") == Mode::Invalid);
    assert(P::parse("graphos.block_probe=1 graphos.update_storage=trial") == Mode::Invalid);
    assert(P::parse("graphos.storage_removal=1 graphos.update_storage=verify") == Mode::Invalid);
    assert(P::parse("graphos.block_write=fixture") == Mode::Invalid);
    std::puts("PASS 4: legacy fixture conflict rejection");
    assert(P::parse("graphos.mode=headless\tgraphos.update_storage=install\r\n") == Mode::Install);
    assert(P::parse("other=graphos.update_storage=install") == Mode::Off);
    std::puts("PASS 5: whole-token matching and whitespace handling");
    std::puts("Update storage boot policy: PASS 5/5");
}
