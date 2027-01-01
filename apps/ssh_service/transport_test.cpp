#include "transport.h"

namespace S = YuanxiangOS::SSH;
namespace {
bool fixture_random(uint8_t* output, uint32_t bytes) {
    for (uint32_t i = 0; i != bytes; ++i) output[i] = static_cast<uint8_t>(i + 1);
    return true;
}
}

extern "C" int yuanxiangos_ssh_transport_self_test() {
    S::SessionKeys keys = {};
    for (unsigned i = 0; i != 64; ++i) {
        keys.client_to_server[i] = static_cast<uint8_t>(i);
        keys.server_to_client[i] = static_cast<uint8_t>(255u - i);
    }
    S::Transport server;
    S::PacketCipher client_tx, client_rx;
    uint8_t outgoing[256] = {}, incoming[256] = {}, plain[256] = {};
    uint32_t written = 0, consumed = 0;
    S::View payload = {};
    const uint8_t kex[] = {20, 1, 2, 3};
    const uint8_t newkeys[] = {21};
    const uint8_t service[] = {5, 0, 0, 0, 12, 's','s','h','-','u','s','e','r','a','u','t','h'};

    if (!server.encode({kex, sizeof(kex)}, outgoing, sizeof(outgoing), fixture_random, written)) return 130;
    if (S::decode_plain_packet({outgoing, written}, payload, consumed) != S::PacketResult::Complete) return 131;
    if (!S::equal(payload, {kex, sizeof(kex)})) return 132;
    if (!S::encode_plain_packet({kex, sizeof(kex)}, incoming, sizeof(incoming), fixture_random, written)) return 133;
    if (server.decode({incoming, written}, plain, sizeof(plain), payload, consumed) != S::PacketResult::Complete) return 134;
    if (!server.prepare_keys(keys) || server.established()) return 135;
    if (server.prepare_keys(keys)) return 136;

    // Server NEWKEYS is sent using the old framing and sequence number.
    if (!server.encode({newkeys, sizeof(newkeys)}, outgoing, sizeof(outgoing), fixture_random, written)) return 137;
    if (S::decode_plain_packet({outgoing, written}, payload, consumed) != S::PacketResult::Complete) return 138;
    if (!S::equal(payload, {newkeys, sizeof(newkeys)}) || server.established()) return 139;
    if (!client_rx.initialize({keys.server_to_client, 64}, 2)) return 140;
    if (!client_tx.initialize({keys.client_to_server, 64}, 2)) return 141;

    // The receive direction remains plaintext until client NEWKEYS arrives.
    if (!S::encode_plain_packet({newkeys, sizeof(newkeys)}, incoming, sizeof(incoming), fixture_random, written)) return 142;
    if (server.decode({incoming, written - 1}, plain, sizeof(plain), payload, consumed) != S::PacketResult::NeedMore) return 143;
    if (server.established() || consumed) return 144;
    if (server.decode({incoming, written}, plain, sizeof(plain), payload, consumed) != S::PacketResult::Complete) return 145;
    if (!server.established()) return 146;

    if (!client_tx.seal({service, sizeof(service)}, incoming, sizeof(incoming), fixture_random, written)) return 147;
    if (server.decode({incoming, written}, plain, sizeof(plain), payload, consumed) != S::PacketResult::Complete) return 148;
    if (!S::equal(payload, {service, sizeof(service)})) return 149;
    const uint8_t accepted[] = {6, 0, 0, 0, 12, 's','s','h','-','u','s','e','r','a','u','t','h'};
    if (!server.encode({accepted, sizeof(accepted)}, outgoing, sizeof(outgoing), fixture_random, written)) return 150;
    if (client_rx.open({outgoing, written}, plain, sizeof(plain), payload, consumed) != S::PacketResult::Complete) return 151;
    if (!S::equal(payload, {accepted, sizeof(accepted)})) return 152;

    // Authentication failure invalidates both transport directions.
    if (!client_tx.seal({service, sizeof(service)}, incoming, sizeof(incoming), fixture_random, written)) return 153;
    incoming[written - 1] ^= 1;
    if (server.decode({incoming, written}, plain, sizeof(plain), payload, consumed) != S::PacketResult::Invalid) return 154;
    if (!server.failed() || server.established() || consumed || payload.size) return 155;
    if (server.encode({accepted, sizeof(accepted)}, outgoing, sizeof(outgoing), fixture_random, written)) return 156;
    if (server.prepare_keys(keys)) return 157;

    S::Transport premature;
    if (premature.encode({newkeys, sizeof(newkeys)}, outgoing, sizeof(outgoing), fixture_random, written)) return 158;
    if (!premature.failed()) return 159;
    return 0;
}
