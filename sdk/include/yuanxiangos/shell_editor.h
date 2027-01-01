#ifndef YUANXIANGOS_SHELL_EDITOR_H
#define YUANXIANGOS_SHELL_EDITOR_H
#include <stdint.h>

namespace YuanxiangOS::Shell {
class Editor {
public:
    static constexpr unsigned Capacity = 128;
    static constexpr unsigned HistoryCapacity = 16;
    const char* text() const { return line_; }
    unsigned size() const { return size_; }
    unsigned cursor() const { return cursor_; }

    void clear() {
        line_[0] = 0;
        size_ = cursor_ = 0;
        browsing_ = count_;
    }
    bool insert(char c) {
        if (c < 32 || c > 126 || size_ == Capacity) return false;
        for (unsigned i = size_ + 1; i > cursor_; --i) line_[i] = line_[i - 1];
        line_[cursor_++] = c;
        ++size_;
        return true;
    }
    bool backspace() {
        if (!cursor_) return false;
        --cursor_;
        for (unsigned i = cursor_; i < size_; ++i) line_[i] = line_[i + 1];
        --size_;
        return true;
    }
    bool left() { if (!cursor_) return false; --cursor_; return true; }
    bool right() { if (cursor_ == size_) return false; ++cursor_; return true; }
    void home() { cursor_ = 0; }
    void end() { cursor_ = size_; }
    void remember() {
        if (!size_) return;
        if (count_ && same(history_[count_ - 1], line_)) return;
        if (count_ == HistoryCapacity) {
            for (unsigned i = 1; i < count_; ++i) copy(history_[i - 1], history_[i]);
            --count_;
        }
        copy(history_[count_++], line_);
        browsing_ = count_;
    }
    bool older() {
        if (!browsing_) return false;
        if (browsing_ == count_) copy(draft_, line_);
        load(history_[--browsing_]);
        return true;
    }
    bool newer() {
        if (browsing_ >= count_) return false;
        ++browsing_;
        load(browsing_ == count_ ? draft_ : history_[browsing_]);
        return true;
    }
    bool complete(const char* const* commands, unsigned count) {
        if (!size_ || cursor_ != size_) return false;
        const char* match = nullptr;
        for (unsigned i = 0; i < count; ++i) {
            unsigned n = 0;
            while (n < size_ && commands[i][n] && commands[i][n] == line_[n]) ++n;
            if (n != size_) continue;
            if (match) return false;
            match = commands[i];
        }
        if (!match) return false;
        load(match);
        return true;
    }
private:
    char line_[Capacity + 1] = {};
    char history_[HistoryCapacity][Capacity + 1] = {};
    char draft_[Capacity + 1] = {};
    unsigned size_ = 0, cursor_ = 0, count_ = 0, browsing_ = 0;
    static void copy(char* dst, const char* src) {
        unsigned i = 0;
        while (i < Capacity && src[i]) { dst[i] = src[i]; ++i; }
        dst[i] = 0;
    }
    static bool same(const char* a, const char* b) {
        while (*a && *a == *b) { ++a; ++b; }
        return *a == *b;
    }
    void load(const char* source) {
        copy(line_, source);
        size_ = 0;
        while (line_[size_]) ++size_;
        cursor_ = size_;
    }
};
}
#endif
