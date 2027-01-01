#include "transport.h"

extern "C" void yuanxiangos_secure_zero(void*, size_t);

namespace YuanxiangOS::SSH {
namespace {
constexpr uint8_t NewKeys = 21;
}

Transport::~Transport() { fail(); }

void Transport::fail() {
    failed_ = true;
    tx_.clear();
    rx_.clear();
    yuanxiangos_secure_zero(&pending_, sizeof(pending_));
    prepared_ = false;
}

bool Transport::prepare_keys(const SessionKeys& keys) {
    if (failed_ || prepared_ || tx_encrypted_ || rx_encrypted_) return false;
    pending_ = keys;
    prepared_ = true;
    return true;
}

bool Transport::encode(View payload, uint8_t* output, uint32_t capacity, RandomFill random, uint32_t& written) {
    written = 0;
    if (failed_ || !payload.data || !payload.size || tx_sequence_ == UINT32_MAX) {
        fail(); return false;
    }
    const bool newkeys = payload.data[0] == NewKeys;
    if (newkeys && (!prepared_ || tx_encrypted_ || payload.size != 1)) {
        fail(); return false;
    }
    const bool ok = tx_encrypted_ ? tx_.seal(payload, output, capacity, random, written) :
                                   encode_plain_packet(payload, output, capacity, random, written);
    if (!ok) { fail(); return false; }
    ++tx_sequence_;
    if (newkeys) {
        if (!tx_.initialize({pending_.server_to_client, 64}, tx_sequence_)) {
            yuanxiangos_secure_zero(output, written);
            written = 0;
            fail(); return false;
        }
        tx_encrypted_ = true;
        yuanxiangos_secure_zero(pending_.server_to_client, 64);
    }
    return true;
}

PacketResult Transport::decode(View input, uint8_t* plaintext, uint32_t capacity, View& payload, uint32_t& consumed) {
    payload = {};
    consumed = 0;
    if (failed_ || rx_sequence_ == UINT32_MAX) { fail(); return PacketResult::Invalid; }
    const PacketResult result = rx_encrypted_ ? rx_.open(input, plaintext, capacity, payload, consumed) :
                                                decode_plain_packet(input, payload, consumed);
    if (result == PacketResult::NeedMore) return result;
    if (result != PacketResult::Complete) { fail(); return PacketResult::Invalid; }
    ++rx_sequence_;
    if (payload.data[0] == NewKeys) {
        if (!prepared_ || rx_encrypted_ || payload.size != 1 ||
            !rx_.initialize({pending_.client_to_server, 64}, rx_sequence_)) {
            payload = {}; consumed = 0;
            fail(); return PacketResult::Invalid;
        }
        rx_encrypted_ = true;
        yuanxiangos_secure_zero(pending_.client_to_server, 64);
    }
    return PacketResult::Complete;
}

}
