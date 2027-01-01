#ifndef YUANXIANGOS_SERIAL_MANAGEMENT_LINE_H
#define YUANXIANGOS_SERIAL_MANAGEMENT_LINE_H

#include <stdint.h>

namespace YuanxiangOS::Services {

// Bounded ASCII command receiver. A malformed or overflowing line is
// discarded as a whole; it must never execute a valid-looking prefix.
class SerialLine {
public:
    static constexpr unsigned Capacity = 128;
    enum class Result { Pending, Ready, Rejected };

    Result feed(uint8_t byte) {
        if (byte == '\n' && previous_cr_) {
            previous_cr_ = false;
            return Result::Pending;
        }
        previous_cr_ = byte == '\r';
        if (byte == '\r' || byte == '\n') {
            const bool invalid = invalid_;
            const bool empty = length_ == 0;
            text_[length_] = 0;
            length_ = 0;
            invalid_ = false;
            if (invalid) return Result::Rejected;
            return empty ? Result::Pending : Result::Ready;
        }
        if (invalid_) return Result::Pending;
        if (byte == 8 || byte == 127) {
            if (length_) text_[--length_] = 0;
            return Result::Pending;
        }
        if (byte < 32 || byte > 126 || length_ >= Capacity) {
            invalid_ = true;
            return Result::Pending;
        }
        text_[length_++] = static_cast<char>(byte);
        text_[length_] = 0;
        return Result::Pending;
    }

    // A UART receive error invalidates the entire current command.
    void invalidate() { invalid_ = true; }
    const char* text() const { return text_; }

private:
    char text_[Capacity + 1]{};
    unsigned length_ = 0;
    bool invalid_ = false;
    bool previous_cr_ = false;
};

}
#endif
