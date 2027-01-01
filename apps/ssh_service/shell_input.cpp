#include "shell_input.h"

namespace YuanxiangOS::SSH {

void ShellInput::clear() {
    for (unsigned i = 0; i != sizeof(buffer_); ++i) buffer_[i] = 0;
    length_ = 0;
    overflow_ = false;
    invalid_ = false;
}

InputResult ShellInput::feed(uint8_t byte) {
    if (byte == '\n' && previous_cr_) {
        previous_cr_ = false;
        return InputResult::Pending;
    }
    previous_cr_ = byte == '\r';
    if (byte == '\r' || byte == '\n') {
        if (overflow_) return InputResult::Overflow;
        if (invalid_) return InputResult::Invalid;
        if (!length_) return InputResult::Pending;
        return InputResult::Command;
    }
    if (byte == 4 && !length_ && !overflow_ && !invalid_) return InputResult::Exit;
    if (overflow_ || invalid_) return InputResult::Pending;
    if (byte == 8 || byte == 127) {
        if (length_) buffer_[--length_] = 0;
        return InputResult::Pending;
    }
    if (byte < 32 || byte > 126) {
        invalid_ = true;
        return InputResult::Pending;
    }
    if (length_ == 128) {
        overflow_ = true;
        return InputResult::Pending;
    }
    buffer_[length_++] = static_cast<char>(byte);
    buffer_[length_] = 0;
    return InputResult::Pending;
}

bool shell_input_self_test() {
    ShellInput input;
    const char command[] = "version";
    for (unsigned i = 0; i != sizeof(command) - 1; ++i) {
        if (input.feed(command[i]) != InputResult::Pending) return false;
    }
    if (input.feed('\r') != InputResult::Command || input.size() != 7) return false;
    for (unsigned i = 0; i != 7; ++i) if (input.command()[i] != command[i]) return false;
    input.clear();
    if (input.feed('\n') != InputResult::Pending) return false;
    input.feed('a');
    input.feed('b');
    input.feed(127);
    if (input.size() != 1 || input.command()[0] != 'a') return false;
    input.clear();
    for (unsigned i = 0; i != 129; ++i) input.feed('x');
    if (input.feed('\n') != InputResult::Overflow) return false;
    input.clear();
    input.feed(27);
    input.feed('h');
    if (input.feed('\n') != InputResult::Invalid) return false;
    input.clear();
    if (input.feed(4) != InputResult::Exit) return false;
    return true;
}
}
