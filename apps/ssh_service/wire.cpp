#include "wire.h"

namespace YuanxiangOS::SSH {

bool Reader::bytes(uint32_t count, View& value) {
    value = {};
    if (!valid_ || count > input_.size - position_) {
        valid_ = false;
        return false;
    }
    value = {input_.data ? input_.data + position_ : nullptr, count};
    position_ += count;
    return true;
}

bool Reader::byte(uint8_t& value) {
    View part = {};
    if (!bytes(1, part)) return false;
    value = part.data[0];
    return true;
}

bool Reader::boolean(bool& value) {
    uint8_t raw = 0;
    if (!byte(raw)) return false;
    value = raw != 0;
    return true;
}

bool Reader::uint32(uint32_t& value) {
    View part = {};
    if (!bytes(4, part)) return false;
    value = (static_cast<uint32_t>(part.data[0]) << 24) |
            (static_cast<uint32_t>(part.data[1]) << 16) |
            (static_cast<uint32_t>(part.data[2]) << 8) | part.data[3];
    return true;
}

bool Reader::string(View& value, uint32_t limit) {
    value = {};
    uint32_t length = 0;
    if (!uint32(length) || length > limit) {
        valid_ = false;
        return false;
    }
    return bytes(length, value);
}

bool Writer::bytes(View value) {
    if (!valid_ || (value.size && !value.data) || value.size > capacity_ - position_) {
        valid_ = false;
        return false;
    }
    for (uint32_t i = 0; i != value.size; ++i) output_[position_ + i] = value.data[i];
    position_ += value.size;
    return true;
}

bool Writer::byte(uint8_t value) { return bytes({&value, 1}); }
bool Writer::boolean(bool value) { return byte(value ? 1 : 0); }

bool Writer::uint32(uint32_t value) {
    const uint8_t raw[4] = {static_cast<uint8_t>(value >> 24), static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value)};
    return bytes({raw, sizeof(raw)});
}

bool Writer::string(View value) {
    return uint32(value.size) && bytes(value);
}

bool Writer::text(const char* value) {
    if (!value) { valid_ = false; return false; }
    uint32_t count = 0;
    while (count < MaxPacketBytes && value[count]) ++count;
    if (count == MaxPacketBytes) { valid_ = false; return false; }
    return string({reinterpret_cast<const uint8_t*>(value), count});
}

bool Writer::positive_mpint(View value) {
    if (value.size > MaxPacketBytes || (value.size && !value.data)) {
        valid_ = false;
        return false;
    }
    while (value.size && !value.data[0]) { ++value.data; --value.size; }
    if (!value.size) return uint32(0);
    const bool leading_zero = (value.data[0] & 128u) != 0;
    if (!uint32(value.size + (leading_zero ? 1u : 0u))) return false;
    if (leading_zero && !byte(0)) return false;
    return bytes(value);
}

bool equal(View a, View b) {
    if (a.size != b.size) return false;
    if (a.size && (!a.data || !b.data)) return false;
    for (uint32_t i = 0; i != a.size; ++i) if (a.data[i] != b.data[i]) return false;
    return true;
}

bool equal_text(View value, const char* text) {
    if (!text || (value.size && !value.data)) return false;
    for (uint32_t i = 0; i != value.size; ++i) {
        if (!text[i] || value.data[i] != static_cast<uint8_t>(text[i])) return false;
    }
    return text[value.size] == 0;
}

bool valid_name_list(View value, bool allow_empty) {
    if (!value.size) return allow_empty;
    if (!value.data || value.size > MaxNameListBytes) return false;
    uint32_t token = 0;
    for (uint32_t i = 0; i != value.size; ++i) {
        const uint8_t c = value.data[i];
        if (c == ',') {
            if (!token) return false;
            token = 0;
        } else {
            if (c < 33 || c > 126 || ++token > 64) return false;
        }
    }
    return token != 0;
}

bool contains_name(View list, View name) {
    if (!valid_name_list(list) || !name.size || !name.data) return false;
    uint32_t start = 0;
    for (uint32_t i = 0; i <= list.size; ++i) {
        if (i != list.size && list.data[i] != ',') continue;
        if (equal({list.data + start, i - start}, name)) return true;
        start = i + 1;
    }
    return false;
}

bool valid_identification(View value) {
    constexpr char prefix[] = "SSH-2.0-";
    if (!value.data || value.size <= sizeof(prefix) - 1 || value.size > MaxIdentificationBytes - 2) return false;
    for (unsigned i = 0; i != sizeof(prefix) - 1; ++i) {
        if (value.data[i] != static_cast<uint8_t>(prefix[i])) return false;
    }
    // Require a nonempty software version; optional comments follow a space.
    if (value.data[sizeof(prefix) - 1] == ' ') return false;
    for (uint32_t i = sizeof(prefix) - 1; i != value.size; ++i) {
        if (value.data[i] < 32 || value.data[i] > 126) return false;
    }
    return true;
}

}
