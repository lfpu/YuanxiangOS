#ifndef YUANXIANGOS_SSH_TERMINAL_QUEUE_H
#define YUANXIANGOS_SSH_TERMINAL_QUEUE_H
#include <stdint.h>

namespace YuanxiangOS::SSH {
// Bounded FIFO for terminal output awaiting remote channel credit.
// Owned by a single authenticated session, never shared across clients.
template<unsigned Capacity>
class TerminalQueue {
public:
    static_assert(Capacity > 0, "Queue capacity must be positive");
    unsigned size() const { return size_; }
    unsigned available() const { return Capacity - size_; }
    bool empty() const { return size_ == 0; }
    bool append(const uint8_t* data, unsigned bytes) {
        if (bytes > available() || (!data && bytes)) return false;
        for (unsigned i = 0; i < bytes; ++i) {
            storage_[(head_ + size_ + i) % Capacity] = data[i];
        }
        size_ += bytes;
        return true;
    }
    unsigned peek(uint8_t* output, unsigned maximum) const {
        if (!output) return 0;
        const unsigned bytes = maximum < size_ ? maximum : size_;
        for (unsigned i = 0; i < bytes; ++i) output[i] = storage_[(head_ + i) % Capacity];
        return bytes;
    }
    bool consume(unsigned bytes) {
        if (bytes > size_) return false;
        for (unsigned i = 0; i < bytes; ++i) storage_[(head_ + i) % Capacity] = 0;
        head_ = (head_ + bytes) % Capacity;
        size_ -= bytes;
        return true;
    }
    void clear() {
        for (unsigned i = 0; i < Capacity; ++i) storage_[i] = 0;
        head_ = size_ = 0;
    }
private:
    uint8_t storage_[Capacity] = {};
    unsigned head_ = 0;
    unsigned size_ = 0;
};
}
#endif
