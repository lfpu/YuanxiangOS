#include "packet.h"

namespace S = YuanxiangOS::SSH;
namespace {
// Deterministic padding is restricted to this test translation unit.
bool fixture_random(uint8_t* output, uint32_t bytes) {
    for (uint32_t i = 0; i != bytes; ++i) output[i] = static_cast<uint8_t>(i + 1);
    return true;
}
bool failing_random(uint8_t*, uint32_t) { return false; }
}

extern "C" int yuanxiangos_ssh_packet_self_test() {
    uint8_t buffer[256] = {};
    const uint8_t message[] = {20, 1, 2, 3, 4, 5, 6, 7};
    uint32_t written = 0, consumed = 0;
    S::View payload = {};
    if (!S::encode_plain_packet({message, sizeof(message)}, buffer, sizeof(buffer), fixture_random, written)) return 50;
    if (written < 16 || written % 8) return 51;
    for (uint32_t i = 0; i != written; ++i) {
        if (S::decode_plain_packet({buffer, i}, payload, consumed) != S::PacketResult::NeedMore || consumed) return 52;
    }
    if (S::decode_plain_packet({buffer, written}, payload, consumed) != S::PacketResult::Complete) return 53;
    if (consumed != written || !S::equal(payload, {message, sizeof(message)})) return 54;
    if (S::decode_plain_packet({buffer, written + 8}, payload, consumed) != S::PacketResult::Complete || consumed != written) return 55;
    const uint8_t saved = buffer[4];
    buffer[4] = 3;
    if (S::decode_plain_packet({buffer, written}, payload, consumed) != S::PacketResult::Invalid) return 56;
    buffer[4] = 255;
    if (S::decode_plain_packet({buffer, written}, payload, consumed) != S::PacketResult::Invalid) return 57;
    buffer[4] = saved;
    buffer[0] = 255;
    if (S::decode_plain_packet({buffer, written}, payload, consumed) != S::PacketResult::Invalid) return 58;
    if (S::encode_plain_packet({message, sizeof(message)}, buffer, 8, fixture_random, written) || written) return 59;
    if (S::encode_plain_packet({message, sizeof(message)}, buffer, sizeof(buffer), failing_random, written) || written) return 60;
    return 0;
}
