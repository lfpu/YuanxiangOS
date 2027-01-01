#include "../../kernel/memory/address_space_owners.h"
#include <cassert>
#include <cstdio>
#include <mutex>
#include <thread>
#include <atomic>

using YuanxiangOS::Memory::Smp::AddressSpaceOwners;

static void lifecycle() {
    AddressSpaceOwners owner;
    assert(!owner.initialize(0));
    assert(!owner.initialize(0x1001));
    assert(!owner.enter(0));
    assert(!owner.can_edit(0));
    assert(!owner.begin_retirement());
    assert(owner.initialize(0x2000));
    assert(!owner.initialize(0x3000));
    assert(owner.can_edit(0));
    assert(owner.enter(0));
    assert(owner.active() && owner.owned_by(0));
    assert(owner.enter(0));
    assert(!owner.enter(1));
    assert(!owner.can_edit(1));
    assert(!owner.leave(1));
    assert(!owner.begin_retirement());
    assert(owner.can_edit(0));
    assert(owner.leave(0));
    assert(!owner.leave(0));
    assert(owner.enter(0xffffffffu));
    assert(owner.owned_by(0xffffffffu));
    assert(owner.leave(0xffffffffu));
    assert(owner.begin_retirement());
    assert(owner.retiring());
    assert(owner.directory() == 0x2000);
    assert(!owner.enter(0));
    assert(!owner.can_edit(0));
    assert(!owner.begin_retirement());
    assert(!owner.initialize(0x3000));
    assert(owner.finish_retirement());
    assert(!owner.directory());
    assert(!owner.finish_retirement());
    assert(owner.initialize(0x3000));
    assert(owner.enter(2));
    assert(owner.leave(2));
    assert(owner.begin_retirement());
    assert(owner.finish_retirement());
    std::puts("[PASS] Hardware owner lifecycle, migration and fail-closed retirement");
}

static void competition() {
    AddressSpaceOwners owner;
    assert(owner.initialize(0x4000));
    std::mutex lock;
    std::atomic<unsigned> arrived{0};
    std::atomic<unsigned> attempted{0};
    std::atomic<unsigned> winners{0};
    std::thread workers[8];
    for (unsigned id=0; id<8; ++id) {
        workers[id]=std::thread([&,id] {
            ++arrived;
            while (arrived.load()!=8) std::this_thread::yield();
            bool won;
            {
                std::lock_guard<std::mutex> guard(lock);
                won=owner.enter(id);
                if (won) ++winners;
                else {
                    assert(!owner.can_edit(id));
                    assert(!owner.leave(id));
                    assert(!owner.begin_retirement());
                }
            }
            ++attempted;
            while (attempted.load()!=8) std::this_thread::yield();
            if (won) {
                std::lock_guard<std::mutex> guard(lock);
                assert(owner.leave(id));
            }
        });
    }
    for (auto& worker:workers) worker.join();
    assert(winners.load()==1);
    assert(owner.begin_retirement());
    assert(owner.finish_retirement());
    std::puts("[PASS] Eight competing CPU owners, exactly one winner");
}

static void shared_reservation() {
    AddressSpaceOwners owner;
    assert(owner.initialize(0x5000));
    assert(owner.enter(3));
    assert(!owner.reserve_shared());
    assert(owner.leave(3));
    assert(owner.reserve_shared());
    assert(owner.shared_reserved());
    assert(!owner.reserve_shared());
    for (unsigned id=0; id<8; ++id) {
        assert(!owner.enter(id));
        assert(!owner.can_edit(id));
        assert(!owner.leave(id));
    }
    assert(!owner.begin_retirement());
    assert(!owner.finish_retirement());
    assert(!owner.initialize(0x6000));
    assert(owner.directory() == 0x5000);
    assert(owner.release_shared());
    assert(!owner.release_shared());
    assert(owner.begin_retirement());
    assert(!owner.reserve_shared());
    assert(owner.finish_retirement());
    assert(owner.initialize(0x6000));
    assert(!owner.shared_reserved());
    std::puts("[PASS] Shared protocol reservation excludes ordinary activation, mutation and retirement");
}

int main() {
    lifecycle();
    shared_reservation();
    for (unsigned i=0; i<32; ++i) competition();
    std::puts("[PASS] Address space hardware ownership acceptance");
}
