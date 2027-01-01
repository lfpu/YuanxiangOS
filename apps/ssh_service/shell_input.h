#ifndef YUANXIANGOS_SSH_SHELL_INPUT_H
#define YUANXIANGOS_SSH_SHELL_INPUT_H
#include <stdint.h>

namespace YuanxiangOS::SSH {

enum class InputResult { Pending, Command, Overflow, Exit, Invalid };

// Restricted line-oriented input. No terminal escape interpretation.
class ShellInput {
public:
    InputResult feed(uint8_t byte);
    const char* command() const { return buffer_; }
    uint32_t size() const { return length_; }
    void clear();
private:
    char buffer_[129] = {};
    uint32_t length_ = 0;
    bool overflow_ = false;
    bool invalid_ = false;
    bool previous_cr_ = false;
};

bool shell_input_self_test();
}
#endif
