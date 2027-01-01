#ifndef YUANXIANGOS_SSH_WIRE_H
#define YUANXIANGOS_SSH_WIRE_H

#include <stdint.h>
#include <stddef.h>

namespace YuanxiangOS::SSH {

constexpr uint32_t MaxPacketBytes = 35000;
constexpr uint32_t MaxIdentificationBytes = 255;
constexpr uint32_t MaxNameListBytes = 4096;

struct View {
    const uint8_t* data;
    uint32_t size;
};

class Reader {
public:
    explicit Reader(View input) : input_(input), position_(0), valid_(input.data || !input.size) {}
    bool byte(uint8_t& value);
    bool boolean(bool& value);
    bool uint32(uint32_t& value);
    bool bytes(uint32_t count, View& value);
    bool string(View& value, uint32_t limit = MaxPacketBytes);
    bool done() const { return valid_ && position_ == input_.size; }
    bool valid() const { return valid_; }
    uint32_t remaining() const { return valid_ ? input_.size - position_ : 0; }
private:
    View input_;
    uint32_t position_;
    bool valid_;
};

class Writer {
public:
    Writer(uint8_t* output, uint32_t capacity) : output_(output), capacity_(capacity), position_(0), valid_(output || !capacity) {}
    bool byte(uint8_t value);
    bool boolean(bool value);
    bool uint32(uint32_t value);
    bool bytes(View value);
    bool string(View value);
    bool text(const char* value);
    bool positive_mpint(View big_endian);
    bool valid() const { return valid_; }
    View result() const { return valid_ ? View{output_, position_} : View{nullptr, 0}; }
private:
    uint8_t* output_;
    uint32_t capacity_;
    uint32_t position_;
    bool valid_;
};

bool equal(View a, View b);
bool equal_text(View value, const char* text);
bool valid_name_list(View value, bool allow_empty = false);
bool contains_name(View list, View name);
bool valid_identification(View value);

}
#endif
