#ifndef YUANXIANGOS_SSH_ENCRYPTED_PACKET_H
#define YUANXIANGOS_SSH_ENCRYPTED_PACKET_H
#include "packet.h"

namespace YuanxiangOS::SSH {

constexpr uint32_t AuthenticationTagBytes = 16;
constexpr uint32_t MaxEncryptedPacketBytes = MaxPacketBytes + AuthenticationTagBytes;

// One instance per direction. Any authentication or framing failure is fatal.
// A fresh instance must only be initialized with newly derived session keys.
class PacketCipher {
public:
    PacketCipher() = default;
    ~PacketCipher();
    PacketCipher(const PacketCipher&) = delete;
    PacketCipher& operator=(const PacketCipher&) = delete;
    bool initialize(View key, uint32_t initial_sequence);
    bool seal(View payload, uint8_t* output, uint32_t capacity, RandomFill random, uint32_t& written);
    PacketResult open(View input, uint8_t* plaintext, uint32_t capacity, View& payload, uint32_t& consumed);
    void clear();
private:
    uint8_t key_[64] = {};
    uint32_t sequence_ = 0;
    uint32_t packets_ = 0;
    bool active_ = false;
};

}
#endif
