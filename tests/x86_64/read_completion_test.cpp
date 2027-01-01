#include "../../kernel/storage/read_completion.h"
#include <cassert>
#include <cstdio>

using namespace YuanxiangOS::Storage;
using C=ReadCompletion;

int main() {
    C request;
    C::Ticket first{},next{};
    assert(!request.reserve(0,1,1,first));
    assert(!request.reserve(1,0,1,first));
    assert(!request.reserve(1,1,0,first));
    assert(!request.reserve(1,1,9,first));
    assert(request.reserve(1,1,8,first));
    assert(!request.reserve(1,1,1,next));
    assert(!request.finish(first,Result::Ok,true));
    assert(request.cancel(first));
    assert(!request.publish(first));
    std::puts("[PASS] Invalid reservation and unpublished cancellation");

    for (unsigned i=0;i<10000;++i) {
        assert(request.reserve(1,2,8,next));
        assert(next.sequence>first.sequence);
        assert(!request.publish(first));
        auto wrong=next;
        ++wrong.media;
        assert(!request.publish(wrong));
        assert(request.publish(next));
        assert(!request.publish(next));
        assert(!request.retire(next));
        assert(!request.finish(first,Result::Ok,true));
        assert(!request.finish(next,Result::Busy,true));
        assert(request.finish(next,Result::Ok,true));
        C::State state{};
        Result result{};
        uint32_t bytes=0;
        assert(request.inspect(next,state,result,bytes));
        assert(state==C::State::Completed && result==Result::Ok && bytes==4096);
        assert(!request.finish(next,Result::Ok,true));
        assert(request.retire(next));
        assert(!request.inspect(next,state,result,bytes));
        first=next;
    }
    std::puts("[PASS] 10000 generation-bound single completions and stale ticket rejection");

    assert(request.reserve(1,3,1,next));
    assert(request.publish(next));
    assert(request.cancel(next));
    assert(request.state()==C::State::Abandoned);
    assert(!request.reserve(1,4,1,first));
    assert(!request.retire(next));
    assert(request.finish(next,Result::Ok,true));
    assert(request.state()==C::State::Empty);
    std::puts("[PASS] Published cancellation retains ownership until hardware confirmation");

    assert(request.reserve(1,4,1,next));
    assert(request.publish(next));
    assert(request.finish(next,Result::Timeout,true));
    C::State state{};
    Result result{};
    uint32_t bytes=0;
    assert(request.inspect(next,state,result,bytes));
    assert(state==C::State::Completed && result==Result::Timeout);
    assert(request.retire(next));
    std::puts("[PASS] Confirmed reset permits terminal error retirement");

    assert(request.reserve(1,5,1,next));
    assert(request.publish(next));
    assert(request.cancel(next));
    assert(request.finish(next,Result::Timeout,false));
    assert(request.inspect(next,state,result,bytes));
    assert(state==C::State::Quarantined && result==Result::DeviceFailed);
    assert(!request.cancel(next));
    assert(!request.retire(next));
    assert(!request.finish(next,Result::Ok,true));
    assert(!request.reserve(1,6,1,first));
    std::puts("[PASS] Unconfirmed hardware departure permanently retains request ownership");
    std::puts("[PASS] Read completion ownership acceptance 5/5");
}
