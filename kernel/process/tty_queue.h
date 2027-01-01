#ifndef YUANXIANGOS_PROCESS_TTY_QUEUE_H
#define YUANXIANGOS_PROCESS_TTY_QUEUE_H

#include <stdint.h>

namespace YuanxiangOS::Process::Tty {

// Serialized kernel context only. Fixed storage, no allocation or waits.
// Reading and consuming are separate so failed user-memory copies cannot
// discard queued data. Consumed bytes are erased before storage reuse.
template<uint32_t Capacity>
class Queue {
    static_assert(Capacity > 0 && Capacity <= UINT32_MAX / 2,
                  "Invalid terminal queue capacity");
    uint8_t storage_[Capacity]{};
    uint32_t head_ = 0;
    uint32_t size_ = 0;

public:
    uint32_t size() const { return size_; }
    uint32_t available() const { return Capacity - size_; }
    bool empty() const { return size_ == 0; }

    uint32_t write(const uint8_t* data, uint32_t bytes) {
        if (!data || !bytes) return 0;
        const uint32_t count = bytes < available() ? bytes : available();
        for (uint32_t i = 0; i < count; ++i)
            storage_[(head_ + size_ + i) % Capacity] = data[i];
        size_ += count;
        return count;
    }

    uint32_t peek(uint8_t* output, uint32_t bytes) const {
        if (!output || !bytes) return 0;
        const uint32_t count = bytes < size_ ? bytes : size_;
        for (uint32_t i = 0; i < count; ++i)
            output[i] = storage_[(head_ + i) % Capacity];
        return count;
    }

    bool consume(uint32_t bytes) {
        if (bytes > size_) return false;
        for (uint32_t i = 0; i < bytes; ++i)
            storage_[(head_ + i) % Capacity] = 0;
        head_ = (head_ + bytes) % Capacity;
        size_ -= bytes;
        if (!size_) head_ = 0;
        return true;
    }

    void clear() {
        for (auto& byte : storage_) byte = 0;
        head_ = 0;
        size_ = 0;
    }
};

} // namespace YuanxiangOS::Process::Tty
#endif
