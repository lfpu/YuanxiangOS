#ifndef YUANXIANGOS_SSH_TRANSPORT_H
#define YUANXIANGOS_SSH_TRANSPORT_H
#include "encrypted_packet.h"
#include "key_exchange.h"

namespace YuanxiangOS::SSH {

// Server-side transport for the initial key exchange.
// A failed transport must be destroyed, never restarted with the same keys.
class Transport {
public:
    Transport() = default;
    ~Transport();
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;
    bool prepare_keys(const SessionKeys& keys);
    bool encode(View payload, uint8_t* output, uint32_t capacity, RandomFill random, uint32_t& written);
    PacketResult decode(View input, uint8_t* plaintext, uint32_t capacity, View& payload, uint32_t& consumed);
    bool established() const { return !failed_ && tx_encrypted_ && rx_encrypted_; }
    bool failed() const { return failed_; }
    void fail();
private:
    PacketCipher tx_, rx_;
    SessionKeys pending_ = {};
    uint32_t tx_sequence_ = 0;
    uint32_t rx_sequence_ = 0;
    bool prepared_ = false;
    bool tx_encrypted_ = false;
    bool rx_encrypted_ = false;
    bool failed_ = false;
};

}
#endif
