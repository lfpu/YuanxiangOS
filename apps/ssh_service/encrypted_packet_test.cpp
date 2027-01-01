#include "encrypted_packet.h"
#include "packet_vectors.h"

namespace S = YuanxiangOS::SSH;
namespace {
template <size_t N> S::View view(const uint8_t (&data)[N]) {
    return {data, static_cast<uint32_t>(N)};
}
bool fixture_random(uint8_t* output, uint32_t length) {
    for (uint32_t i = 0; i != length; ++i) output[i] = static_cast<uint8_t>(i + 1);
    return true;
}
}

extern "C" int yuanxiangos_ssh_encrypted_packet_self_test() {
    S::PacketCipher sender, receiver;
    if (!sender.initialize(view(packet_key), 7) || !receiver.initialize(view(packet_key), 7)) return 74;
    uint8_t buffer[256] = {}, plaintext[256] = {};
    uint32_t written = 0, consumed = 0;
    S::View payload = {};
    if (!sender.seal(view(packet_payload), buffer, sizeof(buffer), fixture_random, written)) return 75;
    if (!S::equal({buffer, written}, view(packet_first))) return 76;
    for (uint32_t i = 0; i != written; ++i) {
        if (receiver.open({buffer, i}, plaintext, sizeof(plaintext), payload, consumed) != S::PacketResult::NeedMore || consumed || payload.size) return 77;
    }
    if (receiver.open({buffer, written}, plaintext, sizeof(plaintext), payload, consumed) != S::PacketResult::Complete) return 78;
    if (consumed != written || !S::equal(payload, view(packet_payload))) return 79;
    if (!sender.seal(view(packet_payload), buffer, sizeof(buffer), fixture_random, written)) return 80;
    if (!S::equal({buffer, written}, view(packet_second))) return 81;
    if (receiver.open({buffer, written}, plaintext, sizeof(plaintext), payload, consumed) != S::PacketResult::Complete) return 82;
    if (!S::equal(payload, view(packet_payload))) return 83;
    // Replay under the next sequence number must fail.
    if (receiver.open({buffer, written}, plaintext, sizeof(plaintext), payload, consumed) != S::PacketResult::Invalid) return 84;
    if (consumed || payload.size) return 85;
    // Check every ciphertext and tag byte independently for tampering.
    for (uint32_t i = 0; i != sizeof(packet_first); ++i) {
        S::PacketCipher target;
        if (!target.initialize(view(packet_key), 7)) return 86;
        for (uint32_t j = 0; j != sizeof(packet_first); ++j) buffer[j] = packet_first[j];
        buffer[i] ^= 1;
        const auto result = target.open({buffer, sizeof(packet_first)}, plaintext, sizeof(plaintext), payload, consumed);
        if (result == S::PacketResult::Complete || consumed || payload.size) return 87;
        if (result == S::PacketResult::Invalid && target.open(view(packet_first), plaintext, sizeof(plaintext), payload, consumed) != S::PacketResult::Invalid) return 88;
    }
    uint8_t wrong_key[64];
    for (unsigned i = 0; i != sizeof(wrong_key); ++i) wrong_key[i] = packet_key[i];
    wrong_key[0] ^= 1;
    S::PacketCipher wrong;
    if (!wrong.initialize(view(wrong_key), 7)) return 89;
    if (wrong.open(view(packet_first), plaintext, sizeof(plaintext), payload, consumed) != S::PacketResult::Invalid) return 90;
    S::PacketCipher limited;
    if (limited.initialize(view(packet_key), UINT32_MAX)) return 91;
    return 0;
}
