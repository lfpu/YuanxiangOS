#include "../../apps/ssh_service/terminal_output.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <vector>

using namespace YuanxiangOS::SSH;
static std::vector<uint8_t> received;
static std::vector<uint8_t> received_errors;
static unsigned packet_limit = 3;
static bool send_failure = false;

// Test-only destructor for the mocked transport boundary.
// No cryptographic state is initialized by this unit test.
YuanxiangOS::SSH::PacketCipher::~PacketCipher() {}
YuanxiangOS::SSH::Transport::~Transport() {}
// Mock only the encrypted transport boundary; exercise the actual output adapter.
bool SocketStream::send_packet(Transport&, View payload, uint32_t) {
    if (send_failure) return false;
    Reader reader(payload);
    uint8_t type = 0;
    uint32_t channel = 0;
    View data = {};
    assert(reader.byte(type) && (type == 94 || type == 95));
    assert(reader.uint32(channel) && channel == 7);
    if (type == 95) {
        uint32_t code = 0;
        assert(reader.uint32(code) && code == 1);
    }
    assert(reader.string(data) && reader.done());
    assert(data.size > 0 && data.size <= packet_limit);
    auto& destination = type == 95 ? received_errors : received;
    destination.insert(destination.end(), data.data, data.data + data.size);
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
    received.clear();
    received_errors.clear();
    const uint8_t normal[] = {65, 0, 66};
    const uint8_t errors[] = {69, 0, 70};
    assert(output.write_bytes(normal, sizeof(normal)));
    assert(output.write_bytes(errors, sizeof(errors), true));
    assert(pending.size() == 6 && received.empty() && received_errors.empty());
    window = 4;
    assert(output.flush());
    assert(window == 0 && pending.size() == 2);
    assert(received.size() == 3 && received_errors.size() == 1);
    window = 2;
    assert(output.flush());
    assert(pending.empty() && window == 0);
    assert(received_errors.size() == 3);
    assert(std::memcmp(received.data(), normal, sizeof(normal)) == 0);
    assert(std::memcmp(received_errors.data(), errors, sizeof(errors)) == 0);
    std::puts("PASS: independent binary stdout/stderr, extended data type and shared channel credit");
    assert(output.write("xyz"));
    window = 3;
    send_failure = true;
    assert(!output.flush());
    assert(!output.good());
    assert(pending.size() == 3 && window == 3);
    std::puts("[PASS] Terminal output zero credit, partial credit, window recovery, FIFO order, packet limit, CRLF and transport failure");
    return 0;
}
