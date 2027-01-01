#include "../../kernel/arch/x86/process_return_slots64.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>

using namespace YuanxiangOS::X86::ProcessReturnSlots64;

static void lifecycle() {
    Slot slot;
    constexpr StackRange scheduler{0x200000,0x204000};
    constexpr StackRange trap{0x300000,0x304000};
    constexpr uintptr_t rsp=0x203fc8;
    constexpr uintptr_t frame=0x303f50;
    uintptr_t result=123;
    assert(!slot.arm(7,0x400000,trap,rsp,true));
    assert(!slot.prepare(7,{0,0}));
    assert(slot.prepare(7,scheduler));
    assert(!slot.prepare(8,scheduler));
    assert(slot.matches(7) && !slot.matches(8));
    assert(!slot.arm(8,0x400000,trap,rsp,true));
    assert(!slot.arm(7,0x400000,trap,rsp,false));
    assert(!slot.arm(7,0x400001,trap,rsp,true));
    assert(!slot.arm(7,0x400000,scheduler,rsp,true));
    assert(!slot.arm(7,0x400000,trap,rsp+8,true));
    assert(slot.arm(7,0x400000,trap,rsp,true));
    assert(!slot.arm(7,0x400000,trap,rsp,true));
    assert(!slot.finish(7,rsp,true));
    assert(!slot.consume(8,0x400000,frame,176,true,result) && !result);
    assert(!slot.consume(7,0x500000,frame,176,true,result));
    assert(!slot.consume(7,0x400000,frame,176,false,result));
    assert(!slot.consume(7,0x400000,frame,177,true,result));
    assert(!slot.consume(7,0x400000,UINTPTR_MAX,176,true,result));
    assert(!slot.consume(7,0x400000,frame,0,true,result));
    assert(slot.consume(7,0x400000,frame,176,true,result) && result==rsp);
    assert(slot.returning());
    assert(!slot.consume(7,0x400000,frame,176,true,result) && !result);
    assert(!slot.finish(8,rsp,true));
    assert(!slot.finish(7,frame,true));
    assert(!slot.finish(7,rsp,false));
    assert(slot.finish(7,rsp,true));
    assert(!slot.active() && !slot.returning());
    assert(!slot.finish(7,rsp,true));
    assert(slot.arm(7,0x500000,trap,rsp,true));
    assert(slot.consume(7,0x500000,frame,176,true,result));
    assert(slot.finish(7,rsp,true));
    std::puts("[PASS] CPU identity, stack provenance, CR3, IRQ and single-use return contract");
}

static void independent_cpus() {
    Slot slots[8];
    std::thread workers[8];
    std::atomic<unsigned> arrived{0};
    for (unsigned id=0;id<8;++id) {
        const uintptr_t base=0x1000000ULL+id*0x20000ULL;
        assert(slots[id].prepare(1000+id,{base,base+0x4000}));
        workers[id]=std::thread([&,id,base] {
            const StackRange trap{base+0x8000,base+0xc000};
            const uintptr_t rsp=base+0x3fc8;
            const uintptr_t frame=base+0xbf50;
            const uintptr_t directory=0x800000ULL+id*4096;
            ++arrived;
            while (arrived.load()!=8) std::this_thread::yield();
            for (unsigned round=0;round<10000;++round) {
                uintptr_t result=0;
                assert(slots[id].arm(1000+id,directory,trap,rsp,true));
                assert(slots[id].consume(1000+id,directory,frame,176,true,result));
                assert(result==rsp);
                assert(slots[id].finish(1000+id,rsp,true));
            }
        });
    }
    for (auto& worker:workers) worker.join();
    for (auto& slot:slots) assert(!slot.active() && !slot.returning());
    std::puts("[PASS] Eight independent CPU return slots, 80000 complete transactions");
}

int main() {
    lifecycle();
    independent_cpus();
    std::puts("[PASS] Process return slots acceptance");
}
