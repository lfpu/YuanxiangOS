#include "../../apps/ssh_service/terminal_queue.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using YuanxiangOS::SSH::TerminalQueue;

int main() {
    TerminalQueue<8> queue;
    uint8_t output[8] = {};
    const uint8_t first[] = {1, 2, 3, 4, 5, 6};
    const uint8_t second[] = {7, 8, 9, 10, 11, 12};
    assert(queue.empty());
    assert(queue.available() == 8);
    assert(queue.append(first, 6));
    assert(queue.size() == 6);
    assert(!queue.append(second, 3));
    assert(queue.size() == 6);
    assert(queue.peek(output, 4) == 4);
    assert(std::memcmp(output, first, 4) == 0);
    assert(queue.size() == 6);
    assert(queue.consume(4));
    assert(queue.append(second, 6));
    assert(queue.available() == 0);
    const uint8_t expected[] = {5, 6, 7, 8, 9, 10, 11, 12};
    assert(queue.peek(output, 8) == 8);
    assert(std::memcmp(output, expected, 8) == 0);
    assert(!queue.consume(9));
    assert(queue.size() == 8);
    assert(queue.consume(8));
    assert(queue.empty());
    assert(!queue.append(nullptr, 1));
    assert(queue.append(nullptr, 0));
    assert(queue.append(first, 6));
    queue.clear();
    assert(queue.empty());
    assert(queue.available() == 8);
    assert(queue.peek(output, 8) == 0);
    for (unsigned i = 0; i < 10000; ++i) {
        const uint8_t input = static_cast<uint8_t>(i);
        assert(queue.append(&input, 1));
        assert(queue.peek(output, 1) == 1);
        assert(output[0] == input);
        assert(queue.consume(1));
    }
    assert(queue.empty());
    std::puts("[PASS] Terminal FIFO ordering, wraparound, capacity, partial consumption and reset");
    return 0;
}
