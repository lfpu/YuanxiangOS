#include "../../kernel/services/log_buffer.h"
#include <cassert>
#include <cstdio>

namespace L = YuanxiangOS::UserABI::Log;
using YuanxiangOS::Services::Logging::LogBuffer;

int main() {
    LogBuffer buffer;
    L::Page page{};
    L::Request request{L::InterfaceVersion, L::PageCapacity, 0, 0, 0};
    assert(buffer.query(request, page));
    assert(!page.count && !page.more && !page.gap && !page.newest_sequence);
    assert(!buffer.append(0, static_cast<L::Level>(0), L::Source::Runtime, L::Event::RuntimeReady));
    assert(!buffer.append(0, L::Level::Info, static_cast<L::Source>(99), L::Event::RuntimeReady));
    assert(!buffer.append(0, L::Level::Info, L::Source::Runtime, static_cast<L::Event>(99)));
    assert(buffer.sequence() == 0);
    for (uint32_t i = 1; i <= L::Capacity + 20; ++i) {
        assert(buffer.append(i * 10u, i % 2 ? L::Level::Info : L::Level::Error,
            i % 2 ? L::Source::Runtime : L::Source::HTTP,
            L::Event::ServiceStateChanged, i, -7, 9));
    }
    assert(buffer.count() == L::Capacity && buffer.overwritten() == 20);
    assert(buffer.query(request, page));
    assert(page.gap && page.more && page.count == L::PageCapacity);
    assert(page.oldest_sequence == 21 && page.records[0].sequence == 21);
    assert(page.records[0].monotonic_ms == 210 && page.records[0].result == -7);
    assert(page.overwritten == 20 && page.newest_sequence == L::Capacity + 20);
    uint32_t total = 0;
    uint64_t expected = 21;
    do {
        assert(buffer.query(request, page));
        for (uint32_t i = 0; i < page.count; ++i) {
            assert(page.records[i].sequence == expected++);
            ++total;
        }
        request.after_sequence = page.next_sequence;
    } while (page.more);
    assert(total == L::Capacity);
    assert(buffer.query(request, page) && !page.count && !page.more);
    assert(buffer.append(3000, L::Level::Error, L::Source::HTTP, L::Event::ServiceRequest));
    assert(buffer.query(request, page) && page.count == 1 && !page.gap);
    request.after_sequence = 0;
    request.source = static_cast<uint32_t>(L::Source::HTTP);
    request.level = static_cast<uint32_t>(L::Level::Error);
    total = 0;
    do {
        assert(buffer.query(request, page));
        for (uint32_t i = 0; i < page.count; ++i) {
            assert(page.records[i].source == request.source && page.records[i].level == request.level);
            ++total;
        }
        request.after_sequence = page.next_sequence;
    } while (page.more);
    assert(total == 129);
    request.after_sequence = 0;
    request.source = static_cast<uint32_t>(L::Source::Storage);
    assert(buffer.query(request, page) && !page.count && !page.more);
    assert(page.next_sequence == buffer.sequence());
    request.after_sequence = UINT64_MAX;
    assert(!buffer.query(request, page));
    request.after_sequence = 0;
    request.limit = L::PageCapacity + 1;
    assert(!buffer.query(request, page));
    request.limit = 0;
    assert(!buffer.query(request, page));
    request.limit = 1;
    request.version = 0;
    assert(!buffer.query(request, page));
    request.version = L::InterfaceVersion;
    request.source = 99;
    assert(!buffer.query(request, page));
    request.source = 0;
    request.level = 99;
    assert(!buffer.query(request, page));
    std::puts("PASS: log ring capacity, overwrite detection, ordered paging, incremental reads, filters and invalid requests");
}
