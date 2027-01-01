#include "socket_stream.h"
#include <yuanxiangos/network.h>
#include <yuanxiangos/random.h>

extern "C" void yuanxiangos_secure_zero(void*, size_t);

namespace YuanxiangOS::SSH {
namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;
namespace {
uint32_t remaining_ticks(uint32_t deadline) {
    const int32_t delta = static_cast<int32_t>(deadline - U::ticks());
    if (delta <= 0) return 0;
    return delta > 60000 ? 60000u : static_cast<uint32_t>(delta);
}
}

bool hardware_random_fill(uint8_t* output, uint32_t bytes) {
    if (!output || !bytes || bytes > U::MaxRandomBytes) return false;
    return U::get_random(output, bytes) == static_cast<int32_t>(bytes);
}

bool SocketStream::send_all(View data, uint32_t deadline) {
    if (data.size && !data.data) return false;
    uint32_t offset = 0;
    while (offset < data.size) {
        const uint32_t timeout = remaining_ticks(deadline);
        if (!timeout) return false;
        const int32_t event = N::wait(handle_, N::Writable, timeout);
        if (event < 0 || !(event & N::Writable) || (event & N::Disconnected)) return false;
        uint32_t count = data.size - offset;
        if (count > N::MaxTransfer) count = N::MaxTransfer;
        const int32_t result = N::write(handle_, data.data + offset, count);
        if (result == U::WouldBlock) { U::yield(); continue; }
        if (result <= 0 || static_cast<uint32_t>(result) > count) return false;
        offset += static_cast<uint32_t>(result);
    }
    return true;
}

bool SocketStream::refill(uint32_t deadline) {
    if (begin_) {
        const uint32_t count = end_ - begin_;
        for (uint32_t i = 0; i != count; ++i) input_[i] = input_[begin_ + i];
        begin_ = 0;
        end_ = count;
    }
    if (end_ == sizeof(input_)) return false;
    while (true) {
        const uint32_t timeout = remaining_ticks(deadline);
        if (!timeout) return false;
        const int32_t event = N::wait(handle_, N::Readable, timeout);
        if (event < 0 || !(event & N::Readable)) return false;
        uint32_t count = sizeof(input_) - end_;
        if (count > N::MaxTransfer) count = N::MaxTransfer;
        const int32_t result = N::read(handle_, input_ + end_, count);
        if (result == U::WouldBlock) { U::yield(); continue; }
        if (result <= 0 || static_cast<uint32_t>(result) > count) return false;
        end_ += static_cast<uint32_t>(result);
        return true;
    }
}

bool SocketStream::identification(uint8_t* output, uint32_t capacity, uint32_t& length, uint32_t deadline) {
    length = 0;
    if (!output || !capacity) return false;
    while (remaining_ticks(deadline)) {
        for (uint32_t i = begin_; i != end_; ++i) {
            if (input_[i] != '\n') continue;
            const uint32_t raw = i - begin_;
            if (!raw || raw + 1u > MaxIdentificationBytes || input_[i - 1] != '\r') return false;
            const uint32_t count = raw - 1;
            if (count > capacity || !valid_identification({input_ + begin_, count})) return false;
            for (uint32_t j = 0; j != count; ++j) output[j] = input_[begin_ + j];
            begin_ = i + 1;
            length = count;
            return true;
        }
        if (end_ - begin_ >= MaxIdentificationBytes || !refill(deadline)) return false;
    }
    return false;
}

bool SocketStream::receive_packet(Transport& transport, View& payload, uint32_t deadline) {
    payload = {};
    while (remaining_ticks(deadline)) {
        uint32_t consumed = 0;
        const auto result = transport.decode({input_ + begin_, end_ - begin_}, plaintext_, sizeof(plaintext_), payload, consumed);
        if (result == PacketResult::Complete) {
            begin_ += consumed;
            return true;
        }
        if (result == PacketResult::Invalid || !refill(deadline)) break;
    }
    transport.fail();
    payload = {};
    return false;
}

SocketStream::ReceiveResult SocketStream::poll_packet(Transport& transport, View& payload) {
    payload = {};
    for (unsigned attempt = 0; attempt <= 4; ++attempt) {
        uint32_t consumed = 0;
        const auto result = transport.decode({input_ + begin_, end_ - begin_}, plaintext_, sizeof(plaintext_), payload, consumed);
        if (result == PacketResult::Complete) {
            begin_ += consumed;
            return ReceiveResult::Complete;
        }
        if (result == PacketResult::Invalid) break;
        if (attempt == 4) return ReceiveResult::Pending;
        if (begin_) {
            const uint32_t count = end_ - begin_;
            for (uint32_t i = 0; i < count; ++i) input_[i] = input_[begin_ + i];
            begin_ = 0;
            end_ = count;
        }
        if (end_ == sizeof(input_)) break;
        uint32_t count = sizeof(input_) - end_;
        if (count > N::MaxTransfer) count = N::MaxTransfer;
        const int32_t n = N::read(handle_, input_ + end_, count);
        if (n == U::WouldBlock) return ReceiveResult::Pending;
        if (n <= 0 || static_cast<uint32_t>(n) > count) break;
        end_ += static_cast<uint32_t>(n);
    }
    transport.fail();
    payload = {};
    return ReceiveResult::Failed;
}
bool SocketStream::send_packet(Transport& transport, View payload, uint32_t deadline) {
    uint32_t written = 0;
    if (!transport.encode(payload, output_, sizeof(output_), hardware_random_fill, written) ||
        !send_all({output_, written}, deadline)) {
        transport.fail();
        return false;
    }
    return true;
}

void SocketStream::clear() {
    yuanxiangos_secure_zero(input_, sizeof(input_));
    yuanxiangos_secure_zero(plaintext_, sizeof(plaintext_));
    yuanxiangos_secure_zero(output_, sizeof(output_));
    begin_ = end_ = 0;
}

}
