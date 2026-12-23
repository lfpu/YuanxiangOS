#include "../../apps/ssh_service/terminal_output.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <vector>

using namespace GraphOS::SSH;
static std::vector<uint8_t> received;
static unsigned packet_limit = 3;
static bool send_failure = false;

// Test-only destructor for the mocked transport boundary.
// No cryptographic state is initialized by this unit test.
GraphOS::SSH::PacketCipher::~PacketCipher() {}
GraphOS::SSH::Transport::~Transport() {}
// Mock only the encrypted transport boundary; exercise the actual output adapter.
bool SocketStream::send_packet(Transport&, View payload, uint32_t) {
    if (send_failure) return false;
    Reader reader(payload);
    uint8_t type = 0;
    uint32_t channel = 0;
    View data = {};
    assert(reader.byte(type) && type == 94);
    assert(reader.uint32(channel) && channel == 7);
    assert(reader.string(data) && reader.done());
    assert(data.size > 0 && data.size <= packet_limit);
    received.insert(received.end(), data.data, data.data + data.size);
    return true;
}

int main() {
    static SocketStream stream(1);
    static Transport transport;
    TerminalPendingOutput pending;
    uint32_t window = 0;
    TerminalOutput output(stream, transport, 7, window, packet_limit, 1000, pending);
    assert(output.write("abcdef"));
    assert(output.good());
    assert(received.empty());
    assert(pending.size() == 6);
    window = 2;
    assert(output.flush());
    assert(window == 0 && pending.size() == 4);
    assert(output.write("ghi"));
    assert(pending.size() == 7);
    window = 7;
    assert(output.flush());
    assert(window == 0 && pending.empty());
    assert(received.size() == 9);
    assert(std::memcmp(received.data(), "abcdefghi", 9) == 0);
    received.clear();
    assert(output.line("a\nb\n"));
    assert(pending.size() == 6);
    window = 6;
    assert(output.flush());
    assert(pending.empty());
    assert(received.size() == 6);
    assert(std::memcmp(received.data(), "a\r\nb\r\n", 6) == 0);
    assert(output.write("xyz"));
    window = 3;
    send_failure = true;
    assert(!output.flush());
    assert(!output.good());
    assert(pending.size() == 3 && window == 3);
    std::puts("[PASS] Terminal output zero credit, partial credit, window recovery, FIFO order, packet limit, CRLF and transport failure");
    return 0;
}
