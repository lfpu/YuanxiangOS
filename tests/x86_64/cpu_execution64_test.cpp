#include "../../kernel/process/cpu_execution64.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>

using namespace YuanxiangOS::Process::Smp;
struct Task { uint32_t id; };
using Execution = CpuExecution64<Task>;

static void authorization() {
    Execution execution;
    assert(!execution.resolve(0));
    assert(!execution.publish(1));
    assert(!execution.prepare(CpuCapacity,0));
    assert(execution.prepare(0,0));
    assert(!execution.prepare(1,0));
    assert(!execution.prepare(0,9));
    assert(execution.prepare(1,0xffffffffu));
    assert(!execution.publish(0));
    assert(!execution.publish(2));
    assert(!execution.publish(5));
    assert(execution.publish(1));
    assert(execution.published());
    assert(execution.logical_id(0)==0);
    assert(execution.authorized(0));
    assert(!execution.authorized(0xffffffffu));
    assert(!execution.resolve(0xffffffffu));
    assert(!execution.resolve(42));
    assert(!execution.publish(3));
    assert(!execution.prepare(2,42));
    auto* record=execution.resolve(0);
    assert(record && !record->running && !record->ticket.generation);
    Task task{12};
    record->running=&task;
    record->ticket={{2,9},0,11};
    assert(execution.resolve(0)->running==&task);
    assert(!execution.resolve(0xffffffffu));
    std::puts("[PASS] Immutable CPU publication and unauthorized execution rejection");
}

static void independent_records() {
    Execution execution;
    Task tasks[CpuCapacity]{};
    std::thread workers[CpuCapacity];
    std::atomic<unsigned> arrived{0};
    for (uint32_t id=0;id<CpuCapacity;++id) {
        tasks[id].id=id;
        assert(execution.prepare(id,0x100u+id));
    }
    assert(execution.publish((1u<<CpuCapacity)-1u));
    for (uint32_t id=0;id<CpuCapacity;++id) {
        workers[id]=std::thread([&,id] {
            auto* record=execution.resolve(0x100u+id);
            assert(record && execution.logical_id(0x100u+id)==id);
            ++arrived;
            while (arrived.load()!=CpuCapacity) std::this_thread::yield();
            for (uint32_t round=1;round<=10000;++round) {
                assert(!record->running && !record->ticket.generation);
                record->running=&tasks[id];
                record->ticket={{id,1},id,round};
                auto* same=execution.resolve(0x100u+id);
                assert(same==record && same->running->id==id);
                assert(same->ticket.cpu==id && same->ticket.generation==round);
                record->ticket={};
                record->running=nullptr;
            }
        });
    }
    for (auto& worker:workers) worker.join();
    for (uint32_t id=0;id<CpuCapacity;++id) {
        const auto* record=execution.resolve(0x100u+id);
        assert(record && !record->running && !record->ticket.generation);
    }
    std::puts("[PASS] Eight independent CPU execution records, 80000 dispatch lifetimes");
}

int main() {
    authorization();
    independent_records();
    std::puts("[PASS] CPU execution record acceptance 2/2");
}
