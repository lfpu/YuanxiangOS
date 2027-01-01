#ifndef YUANXIANGOS_SSH_SOCKET_STREAM_H
#define YUANXIANGOS_SSH_SOCKET_STREAM_H
#include "transport.h"

namespace YuanxiangOS::SSH {

// Bounded TCP stream adapter for one SSH session.
// Timeout values are absolute kernel tick deadlines.
class SocketStream {
public:
    explicit SocketStream(uint32_t handle) : handle_(handle) {}
    bool send_all(View data, uint32_t deadline);
    bool identification(uint8_t* output, uint32_t capacity, uint32_t& length, uint32_t deadline);
    bool receive_packet(Transport& transport, View& payload, uint32_t deadline);
    enum class ReceiveResult { Pending, Complete, Failed };
    ReceiveResult poll_packet(Transport& transport, View& payload);
    bool send_packet(Transport& transport, View payload, uint32_t deadline);
    void clear();
private:
    bool refill(uint32_t deadline);
    uint32_t handle_;
    uint32_t begin_ = 0;
    uint32_t end_ = 0;
    uint8_t input_[MaxEncryptedPacketBytes] = {};
    uint8_t plaintext_[MaxPacketBytes] = {};
    uint8_t output_[MaxEncryptedPacketBytes] = {};
};

bool hardware_random_fill(uint8_t* output, uint32_t bytes);

}
#endif
