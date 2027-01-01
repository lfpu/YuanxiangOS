#ifndef YUANXIANGOS_WEB_RESPONSE_BUFFER_H
#define YUANXIANGOS_WEB_RESPONSE_BUFFER_H

#include "credential.h"

namespace YuanxiangOS::Web {

// Fixed-capacity response storage. No allocation or silent truncation.
// A failed write invalidates and clears the entire buffer.
template<size_t Capacity>
class ResponseBuffer {
public:
    ResponseBuffer() = default;
    ResponseBuffer(const ResponseBuffer&) = delete;
    ResponseBuffer& operator=(const ResponseBuffer&) = delete;
    ~ResponseBuffer() { clear(); }

    void clear() {
        secure_clear(bytes_, sizeof(bytes_));
        used_ = 0;
        failed_ = false;
    }

    bool append(const char* text, size_t size) {
        if (failed_) return false;
        if ((!text && size) || size > Capacity - used_) return fail();
        for (size_t i = 0; i < size; ++i) bytes_[used_++] = text[i];
        return true;
    }

    bool append(const char* text) {
        if (failed_) return false;
        if (!text) return fail();
        size_t length = 0;
        while (length <= Capacity - used_ && text[length]) ++length;
        if (length > Capacity - used_) return fail();
        return append(text, length);
    }

    bool decimal(uint64_t value) {
        char digits[20]{};
        size_t count = 0;
        do {
            digits[count++] = static_cast<char>('0' + value % 10u);
            value /= 10u;
        } while (value);
        while (count) {
            if (!append(&digits[--count], 1)) return false;
        }
        return true;
    }

    bool hex(const uint8_t* bytes, size_t size) {
        constexpr char alphabet[] = "0123456789abcdef";
        if (failed_) return false;
        if ((!bytes && size) || size > (Capacity - used_) / 2u) return fail();
        for (size_t i = 0; i < size; ++i) {
            bytes_[used_++] = alphabet[bytes[i] >> 4];
            bytes_[used_++] = alphabet[bytes[i] & 15u];
        }
        return true;
    }

    bool valid() const { return !failed_; }
    const char* data() const { return failed_ ? nullptr : bytes_; }
    size_t size() const { return failed_ ? 0 : used_; }

private:
    char bytes_[Capacity]{};
    size_t used_ = 0;
    bool failed_ = false;

    bool fail() {
        clear();
        failed_ = true;
        return false;
    }
};

}
#endif
